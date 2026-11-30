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

static bool getSourceDirectory(const Monitor *monitor, long pid, char *path) {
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

    char path[PATH_MAX];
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

static bool takeSample(Monitor *monitor) {
    assert(monitor);

    const long noPid = 0;
    uint64_t ticks;
    if (read(monitor->timerFd, &ticks, sizeof(ticks)) != (ssize_t)sizeof(ticks) ||
        monitor->pid == noPid) {
        return true;
    }

    char source[PATH_MAX];
    if (!getSourceDirectory(monitor, monitor->pid, source)) {
        fprintf(stderr, "Sampling paused. Use pid PID to continue.\n");
        monitor->pid = noPid;
        return true;
    }

    if (saveSample(source, monitor->backupPath, monitor->sampleNumber + 1) != errSUCCESS) {
        return false;
    }
    ++monitor->sampleNumber;
    return true;
}

static int monitorLoop(Monitor *monitor, int commandFd, int signalFd, bool isDaemonMode) {
    assert(monitor);

    enum { COMMANDS, TIMER, SIGNALS, TERMINAL, FD_COUNT };
    struct pollfd fds[FD_COUNT] = {
        [COMMANDS] = {.fd = commandFd, .events = POLLIN},
        [TIMER] = {.fd = monitor->timerFd, .events = POLLIN},
        [SIGNALS] = {.fd = signalFd, .events = POLLIN},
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
            break;
        }
        if (fds[COMMANDS].revents & POLLIN) {
            readCommands(monitor, commandFd, &commands);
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

static int startMonitor(Monitor *monitor, bool isDaemonMode) {
    assert(monitor);

    char fifoPath[PATH_MAX];
    if (expandPath(fifoPath, monitor->backupPath, "control.fifo") != errSUCCESS) {
        return EXIT_FAILURE;
    }

    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, NULL) == -1) {
        perror("sigprocmask");
        return EXIT_FAILURE;
    }

    if (mkfifo(fifoPath, PRIVATE_FILE_MODE) == -1) {
        perror(fifoPath);
        return EXIT_FAILURE;
    }

    int result = EXIT_FAILURE;
    int commandFd = open(fifoPath, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    int signalFd = signalfd(-1, &signals, SFD_CLOEXEC);
    monitor->timerFd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (commandFd == -1 || signalFd == -1 || monitor->timerFd == -1) {
        perror("monitor descriptors");
    } else if (setSamplingPeriod(monitor->timerFd, DEFAULT_PERIOD_MS)) {
        printf("Monitoring PID %ld\n%s\n", monitor->pid, COMMAND_HELP);
        fflush(stdout);
        result = monitorLoop(monitor, commandFd, signalFd, isDaemonMode);
    }

    if (commandFd >= 0) {
        close(commandFd);
    }
    if (signalFd >= 0) {
        close(signalFd);
    }
    if (monitor->timerFd >= 0) {
        close(monitor->timerFd);
    }
    unlink(fifoPath);
    return result;
}

static bool detachDaemon(const char *backupPath) {
    assert(backupPath);

    char logPath[PATH_MAX];
    if (expandPath(logPath, backupPath, "monitor.log") != errSUCCESS) {
        return false;
    }

    if (signal(SIGHUP, SIG_IGN) == SIG_ERR ||
        close_range(STDERR_FILENO + 1, UINT_MAX, 0) == -1) {
        perror("daemon setup");
        return false;
    }

    if (!freopen(logPath, "a", stdout) || !freopen(logPath, "a", stderr)) {
        perror(logPath);
        return false;
    }

    if (freopen("/dev/null", "r", stdin) == NULL || daemon(0, 1) == -1) {
        perror("daemon");
        return false;
    }
    return true;
}

int runMonitor(long pid, const char *backupPath, bool isDaemonMode) {
    assert(backupPath);

    const mode_t privateUmask = 0077;
    Monitor monitor = {.pid = pid, .running = true};
    char processWorkingDir[PATH_MAX];
    umask(privateUmask);

    if (getProcessWorkingDir(pid, processWorkingDir) != errSUCCESS ||
        initBackup(processWorkingDir, backupPath, monitor.backupPath) != errSUCCESS ||
        saveProcessStat(pid, monitor.backupPath) != errSUCCESS ||
        (isDaemonMode && !detachDaemon(monitor.backupPath))) {

        return EXIT_FAILURE;
    }

    return startMonitor(&monitor, isDaemonMode);
}
