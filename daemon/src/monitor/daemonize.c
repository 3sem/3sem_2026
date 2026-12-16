#define _GNU_SOURCE

#include "monitor/daemonize.h"
#include "files/file_tree.h"
#include "monitor/monitor.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char* absolute_history_path(const char* path) {
    if (*path == '\0') {
        fprintf(stderr, "The history directory is empty\n");
        return NULL;
    }
    if (path[0] == '/') {
        char* result;
        if (asprintf(&result, "%s", path) >= 0)
            return result;
        perror("Could not allocate the daemon history path");
        return NULL;
    }

    char* cwd = getcwd(NULL, 0);
    if (cwd == NULL) {
        perror("Could not read the daemon launch directory");
        return NULL;
    }
    char* result = NULL;
    if (asprintf(&result, "%s/%s", cwd, path) < 0) {
        perror("Could not allocate the daemon history path");
        result = NULL;
    }
    free(cwd);
    return result;
}

static int keep_above_standard_streams(int fd) {
    if (fd == -1 || fd > STDERR_FILENO)
        return fd;

    int replacement = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    int failure = errno;
    close(fd);
    if (replacement == -1)
        errno = failure;
    return replacement;
}

bool redirect_daemon_streams(const char* history_directory) {
    int directory_fd = open(history_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory_fd == -1) {
        perror(history_directory);
        return false;
    }

    int log_fd = keep_above_standard_streams(
        openat(directory_fd, "daemon.log", O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (log_fd == -1)
        perror("daemon.log");
    close(directory_fd);
    if (log_fd == -1)
        return false;

    int null_fd = keep_above_standard_streams(open("/dev/null", O_RDONLY | O_CLOEXEC));
    if (null_fd == -1) {
        perror("/dev/null");
        close(log_fd);
        return false;
    }

    bool success = dup2(null_fd, STDIN_FILENO) != -1 && dup2(log_fd, STDOUT_FILENO) != -1 && dup2(log_fd, STDERR_FILENO) != -1;
    if (!success)
        perror("Could not redirect daemon streams");
    close(null_fd);
    close(log_fd);
    return success;
}

static bool close_inherited_descriptors(int startup_fd) {
    DIR* directory = opendir("/proc/self/fd");
    if (directory == NULL) {
        perror("/proc/self/fd");
        return false;
    }

    int directory_fd = dirfd(directory);
    if (directory_fd == -1) {
        perror("/proc/self/fd");
        closedir(directory);
        return false;
    }

    bool success = true;
    while (true) {
        errno = 0;
        struct dirent* entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) {
                perror("/proc/self/fd");
                success = false;
            }
            break;
        }

        char* end;
        long fd = strtol(entry->d_name, &end, 10);
        if (end != entry->d_name && *end == '\0' && fd > STDERR_FILENO && fd <= INT_MAX && fd != startup_fd && fd != directory_fd)
            close((int)fd);
    }

    if (closedir(directory) == -1) {
        perror("/proc/self/fd");
        success = false;
    }
    return success;
}

static void detach_and_run(long pid,
                           const char* directory,
                           long period_ms,
                           long max_snapshots,
                           int startup_fd) {
    if (setsid() == -1) {
        perror("Could not create the daemon session");
        _exit(EXIT_FAILURE);
    }

    /* The final process stays outside a controlling terminal's session-leader role. */
    pid_t daemon = fork();
    if (daemon == -1) {
        perror("Could not fork the daemon");
        _exit(EXIT_FAILURE);
    }
    if (daemon > 0)
        _exit(EXIT_SUCCESS);

    struct sigaction action = {.sa_handler = SIG_IGN};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGHUP, &action, NULL) == -1 || chdir("/") == -1) {
        perror("Could not prepare the daemon session");
        _exit(EXIT_FAILURE);
    }
    umask(077);
    if (!close_inherited_descriptors(startup_fd))
        _exit(EXIT_FAILURE);

    bool success = run_monitor_detached(pid, directory, period_ms, max_snapshots, startup_fd);
    _exit(success ? EXIT_SUCCESS : EXIT_FAILURE);
}

static bool wait_for_daemon_start(pid_t launcher,
                                  int status_fd,
                                  const char* directory) {
    pid_t waited;
    int status;
    do {
        waited = waitpid(launcher, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        perror("Could not wait for the daemon launcher");
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "The daemon launcher failed\n");
        return false;
    }

    char ready;
    ssize_t count;
    do {
        count = read(status_fd, &ready, 1);
    } while (count == -1 && errno == EINTR);
    if (count == 1 && ready == '1')
        return true;
    if (count == -1)
        perror("Could not read the daemon startup status");
    else
        fprintf(stderr, "The daemon did not start. If available, see %s/daemon.log\n", directory);
    return false;
}

bool start_monitor_daemon(long pid,
                          const char* history_directory,
                          long period_ms,
                          long max_snapshots) {
    char* directory = absolute_history_path(history_directory);
    if (directory == NULL)
        return false;

    int startup[2];
    if (pipe2(startup, O_CLOEXEC) == -1) {
        perror("Could not create the daemon startup pipe");
        free(directory);
        return false;
    }

    startup[1] = keep_above_standard_streams(startup[1]);
    if (startup[1] == -1) {
        perror("Could not reserve the daemon startup descriptor");
        close(startup[0]);
        free(directory);
        return false;
    }

    bool success = false;
    pid_t launcher = fork();
    if (launcher == -1) {
        perror("Could not start the daemon launcher");
    } else if (launcher == 0) {
        close(startup[0]);
        detach_and_run(pid, directory, period_ms, max_snapshots, startup[1]);
    }

    close(startup[1]);
    if (launcher > 0)
        success = wait_for_daemon_start(launcher, startup[0], directory);
    close(startup[0]);
    free(directory);
    return success;
}

char* publish_daemon_pid(const char* directory) {
    char* path = join_path(directory, "daemon.pid");
    if (path == NULL)
        return NULL;

    FILE* stream = fopen(path, "wxe");
    if (stream == NULL) {
        perror(path);
        free(path);
        return NULL;
    }

    bool success = fprintf(stream, "%jd\n", (intmax_t)getpid()) >= 0;
    if (!success)
        perror(path);
    if (fclose(stream) == EOF) {
        perror(path);
        success = false;
    }
    if (!success) {
        remove_file_tree(AT_FDCWD, path);
        free(path);
        return NULL;
    }
    return path;
}

bool notify_monitor_ready(int* startup_fd) {
    if (*startup_fd == -1)
        return true;

    const char ready = '1';
    ssize_t count;
    do {
        count = write(*startup_fd, &ready, 1);
    } while (count == -1 && errno == EINTR);
    if (count != 1)
        perror("Could not send daemon startup status");

    close(*startup_fd);
    *startup_fd = -1;
    return count == 1;
}
