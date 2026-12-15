#define _POSIX_C_SOURCE 200809L

#include "server.h"

#include "serverDispatcher.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <unistd.h>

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
