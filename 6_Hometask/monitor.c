#define _GNU_SOURCE

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include "backup.h"
#include "commands.h"
#include "consts.h"
#include "fileFuncs.h"

bool getSourceDirectory(const Monitor *monitor, long pid, char *path) {
    assert(monitor);
    assert(path);

    if (getProcessWorkingDir(pid, path) != errSUCCESS) {
        return false;
    }
    if (directoryContains(path, monitor->backupPath) ||
        directoryContains(monitor->backupPath, path)) {
        fprintf(stderr, "Backup must be outside the monitored directory\n");
        return false;
    }
    return true;
}

bool setMonitoredPid(Monitor *monitor, long pid) {
    assert(monitor);

    char path[PATH_MAX] = {0};
    if (!getSourceDirectory(monitor, pid, path) ||
        saveProcessStat(pid, monitor->backupPath) != errSUCCESS) {
        return false;
    }

    monitor->pid = pid;
    return true;
}

bool setSamplingPeriod(int timerFd, long milliseconds) {
    const long millisecondsPerSecond = 1000;

    struct itimerspec timer = {0};
    timer.it_value.tv_sec = milliseconds / millisecondsPerSecond;
    timer.it_value.tv_nsec = (milliseconds % millisecondsPerSecond) *
                             NS_PER_MILLISECOND;
    timer.it_interval = timer.it_value;

    if (timerfd_settime(timerFd, 0, &timer, NULL) == -1) {
        perror("timerfd_settime");
        return false;
    }
    return true;
}

bool takeSample(Monitor *monitor) {
    assert(monitor);

    const long noPid = 0;
    uint64_t ticks = 0;
    if (read(monitor->timerFd, &ticks, sizeof(ticks)) != (ssize_t)sizeof(ticks) ||
        monitor->pid == noPid) {
        return true;
    }

    char source[PATH_MAX] = {0};
    if (!getSourceDirectory(monitor, monitor->pid, source)) {
        fprintf(stderr, "Sampling paused. Use pid PID to continue.\n");
        monitor->pid = noPid;
        return true;
    }

    if (saveSample(source, monitor->backupPath, monitor->sampleNumber + 1,
                   &monitor->files) != errSUCCESS) {
        return false;
    }

    ++monitor->sampleNumber;
    return true;
}

int monitorLoop(Monitor *monitor, bool isDaemonMode) {
    assert(monitor);

    enum { COMMANDS, TIMER, SIGNALS, TERMINAL, FD_COUNT };
    struct pollfd fds[FD_COUNT] = {
        [COMMANDS] = {.fd = monitor->commandFd, .events = POLLIN},
        [TIMER] = {.fd = monitor->timerFd, .events = POLLIN},
        [SIGNALS] = {.fd = monitor->signalFd, .events = POLLIN},
        [TERMINAL] = {.fd = isDaemonMode ? -1 : STDIN_FILENO, .events = POLLIN},
    };

    CommandBuffer commands = {0};
    CommandBuffer terminal = {0};

    while (monitor->running) {
        if (poll(fds, FD_COUNT, -1) == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            return EXIT_FAILURE;
        }
        if (fds[SIGNALS].revents & POLLIN) {
            struct signalfd_siginfo signalInfo = {0};
            if (read(monitor->signalFd, &signalInfo, sizeof(signalInfo)) != sizeof(signalInfo)) {
                perror("read signal");
                return EXIT_FAILURE;
            }
            if (signalInfo.ssi_signo == SIGINT || signalInfo.ssi_signo == SIGTERM) {
                break;
            }
        }
        if (fds[COMMANDS].revents & POLLIN) {
            readCommands(monitor, monitor->commandFd, &commands);
        }
        if (fds[TERMINAL].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) {
            if (readCommands(monitor, STDIN_FILENO, &terminal) <= 0) {
                fds[TERMINAL].fd = -1;
            }
        }
        if (monitor->running && (fds[TIMER].revents & POLLIN) && !takeSample(monitor)) {
            return EXIT_FAILURE;
        }
    }

    return EXIT_SUCCESS;
}

int createSignalFd(void) {
    sigset_t signals = {0};
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, NULL) == -1) {
        perror("sigprocmask");
        return -1;
    }
    int signalFd = signalfd(-1, &signals, SFD_CLOEXEC);
    if (signalFd == -1) {
        perror("signalfd");
    }
    return signalFd;
}

int createCommandFd(const char *fifoPath) {
    assert(fifoPath);

    if (mkfifo(fifoPath, PRIVATE_FILE_MODE) == -1) {
        perror(fifoPath);
        return -1;
    }
    int commandFd = open(fifoPath, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (commandFd == -1) {
        perror(fifoPath);
        unlink(fifoPath);
    }
    return commandFd;
}

int startMonitor(Monitor *monitor, bool isDaemonMode) {
    assert(monitor);

    char fifoPath[PATH_MAX] = {0};
    if (expandPath(fifoPath, monitor->backupPath, "control.fifo") != errSUCCESS) {
        return EXIT_FAILURE;
    }
    monitor->commandFd = createCommandFd(fifoPath);
    if (monitor->commandFd == -1) {
        return EXIT_FAILURE;
    }

    monitor->signalFd = createSignalFd();

    monitor->timerFd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);

    int result = EXIT_FAILURE;
    if (monitor->timerFd == -1) {
        perror("timerfd_create");
    } else if (monitor->signalFd != -1 &&
               setSamplingPeriod(monitor->timerFd, DEFAULT_PERIOD_MS)) {
        printf("Monitoring PID %ld\n%s\n", monitor->pid, COMMAND_HELP);
        fflush(stdout);
        result = monitorLoop(monitor, isDaemonMode);
    }

    if (monitor->commandFd >= 0) {
        close(monitor->commandFd);
    }
    if (monitor->signalFd >= 0) {
        close(monitor->signalFd);
    }
    if (monitor->timerFd >= 0) {
        close(monitor->timerFd);
    }
    unlink(fifoPath);

    return result;
}

bool detachDaemon(const char *backupPath) {
    assert(backupPath);

    char logPath[PATH_MAX] = {0};
    if (expandPath(logPath, backupPath, "monitor.log") != errSUCCESS) {
        return false;
    }

    if (signal(SIGHUP, SIG_IGN) == SIG_ERR) {
        perror("signal");
        return false;
    }

    fflush(NULL);
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return false;
    }
    if (pid > 0) {
        _exit(EXIT_SUCCESS);
    }

    const mode_t privateUmask = 0077;
    umask(privateUmask);
    if (setsid() == -1) {
        perror("setsid");
        return false;
    }
    if (chdir("/") == -1) {
        perror("chdir");
        return false;
    }

    long maxFd = sysconf(_SC_OPEN_MAX);
    if (maxFd == -1) {
        perror("sysconf");
        return false;
    }
    for (long fd = STDERR_FILENO + 1; fd < maxFd; ++fd) {
        if (fcntl((int)fd, F_GETFD) != -1) {
            close((int)fd);
        }
    }

    if (!freopen(logPath, "a", stdout) || !freopen(logPath, "a", stderr)) {
        perror(logPath);
        return false;
    }

    if (!freopen("/dev/null", "r", stdin)) {
        perror("/dev/null");
        return false;
    }
    return true;
}

int runMonitor(long pid, const char *backupPath, bool isDaemonMode) {
    assert(backupPath);

    const mode_t privateUmask = 0077;
    Monitor monitor = {
        .pid = pid,
        .running = true,
        .timerFd = -1,
        .commandFd = -1,
        .signalFd = -1,
    };
    char processWorkingDir[PATH_MAX] = {0};
    umask(privateUmask);

    if (getProcessWorkingDir(pid, processWorkingDir) != errSUCCESS ||
        initBackup(processWorkingDir, backupPath, monitor.backupPath,
                   &monitor.files) != errSUCCESS ||
        saveProcessStat(pid, monitor.backupPath) != errSUCCESS ||
        (isDaemonMode && !detachDaemon(monitor.backupPath))) {

        freeFileStates(monitor.files);
        return EXIT_FAILURE;
    }

    int result = startMonitor(&monitor, isDaemonMode);
    freeFileStates(monitor.files);
    if (isDaemonMode) {
        fclose(stdin);
        fclose(stdout);
        fclose(stderr);
    }
    return result;
}
