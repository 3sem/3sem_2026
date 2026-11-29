#include "daemon.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void makeAllDescNull(void);

int runDaemon(DaemonAction action, void *context)
{
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return -1;
    }
    if (pid > 0)
        return 0;

    if (setsid() == -1) {
        perror("setsid");
        _exit(EXIT_FAILURE);
    }

    makeAllDescNull();

    _exit(action(context) == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}

static void makeAllDescNull(void)
{
    int nullFd = open("/dev/null", O_RDWR);
    if (nullFd == -1) {
        perror("/dev/null");
        _exit(EXIT_FAILURE);
    }

    for (int fd = STDIN_FILENO; fd <= STDERR_FILENO; ++fd) {
        if (dup2(nullFd, fd) == -1) {
            perror("dup2");
            _exit(EXIT_FAILURE);
        }
    }
    if (nullFd > STDERR_FILENO)
        close(nullFd);
}
