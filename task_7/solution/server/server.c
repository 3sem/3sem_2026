#define _GNU_SOURCE

#include "server.h"

#include "serverDispatcher.h"
#include "settings.h"

#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <unistd.h>

_Static_assert(MAX_CLIENTS * sizeof(TaskResult_t) <= PIPE_BUF,
               "All outstanding results must fit in the completion pipe");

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

    if (serverLoop(&server, stopFd) == 0)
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
    if (initServerTransmit(&server->transmit) == -1)
        return -1;
    if (pipe2(server->completionPipe, O_CLOEXEC) == -1) {
        perror("pipe2");
        destroyServerTransmit(&server->transmit);
        return -1;
    }
    if (initThreadsPool(&server->pool, WORKER_COUNT, MAX_CLIENTS) == -1) {
        perror("initThreadsPool");
        close(server->completionPipe[0]);
        close(server->completionPipe[1]);
        destroyServerTransmit(&server->transmit);
        return -1;
    }
    return 0;
}

int destroyServer(Server_t *server)
{
    /* Interrupt blocked sends without releasing fd numbers until workers exit. */
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &server->transmit.connections[i];
        if (connection->busy)
            shutdown(connection->fd, SHUT_RDWR);
    }
    destroyThreadsPool(&server->pool);
    close(server->completionPipe[0]);
    close(server->completionPipe[1]);
    return destroyServerTransmit(&server->transmit);
}
