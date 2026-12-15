#define _POSIX_C_SOURCE 200809L

#include "server.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <unistd.h>

static int serverLoop(ServerTransmit_t *transmit, int stopFd);

int runServer(void)
{
    sigset_t stopSignals, previousMask;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGINT);
    sigaddset(&stopSignals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &stopSignals, &previousMask) == -1) {
        perror("sigprocmask");
        return EXIT_FAILURE;
    }

    int result = EXIT_FAILURE;
    int stopFd = signalfd(-1, &stopSignals, SFD_CLOEXEC | SFD_NONBLOCK);
    if (stopFd == -1) {
        perror("signalfd");
        goto cleanup;
    }
    if (stopFd >= FD_SETSIZE) {
        fprintf(stderr, "Signal descriptor exceeds select() limit\n");
        goto cleanup;
    }

    Server_t server;
    if (initServer(&server) == -1)
        goto cleanup;

    if (serverLoop(&server.transmit, stopFd) == 0)
        result = EXIT_SUCCESS;
    if (destroyServer(&server) == -1)
        result = EXIT_FAILURE;

cleanup:
    if (stopFd >= 0)
        close(stopFd);
    if (sigprocmask(SIG_SETMASK, &previousMask, NULL) == -1) {
        perror("sigprocmask");
        result = EXIT_FAILURE;
    }
    return result;
}

int initServer(Server_t *server)
{
    server->pool = (ThreadsPool_t){0};
    return initServerTransmit(&server->transmit);
}

int destroyServer(Server_t *server)
{
    return destroyServerTransmit(&server->transmit);
}

static int serverLoop(ServerTransmit_t *transmit, int stopFd)
{
    while (1) {
        fd_set ready = transmit->readSet;
        fd_set writable = transmit->writeSet;
        FD_SET(stopFd, &ready);
        int maxFd = transmit->maxFd > stopFd ? transmit->maxFd : stopFd;
        if (select(maxFd + 1, &ready, &writable, NULL, NULL) == -1) {
            if (errno == EINTR)
                continue;
            perror("select");
            return -1;
        }

        if (FD_ISSET(stopFd, &ready)) {
            struct signalfd_siginfo info;
            if (read(stopFd, &info, sizeof(info)) == -1) {
                if (errno == EINTR || errno == EAGAIN)
                    continue;
                perror("read signalfd");
                return -1;
            }
            return 0;
        }
        if (processReadySockets(transmit, &ready, &writable) == -1)
            return -1;
    }
}
