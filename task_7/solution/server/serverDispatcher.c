#define _POSIX_C_SOURCE 200809L

#include "serverDispatcher.h"
#include "serverExecutor.h"

#include <errno.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/signalfd.h>
#include <unistd.h>

static int buildFdSets(const ServerTransmit_t *transmit, int stopFd,
                       fd_set *readable, fd_set *writable);
static int processReadySockets(ServerTransmit_t *transmit, const fd_set *readable,
                               const fd_set *writable);

int serverLoop(ServerTransmit_t *transmit, int stopFd)
{
    if (stopFd < 0 || stopFd >= FD_SETSIZE ||
        transmit->listenerFd < 0 || transmit->listenerFd >= FD_SETSIZE) {
        fprintf(stderr, "Invalid descriptor for select()\n");
        return -1;
    }

    while (1) {
        fd_set readable, writable;
        int maxFd = buildFdSets(transmit, stopFd, &readable, &writable);
        if (select(maxFd + 1, &readable, &writable, NULL, NULL) == -1) {
            if (errno == EINTR)
                continue;
            perror("select");
            return -1;
        }

        if (FD_ISSET(stopFd, &readable)) {
            struct signalfd_siginfo info;
            if (read(stopFd, &info, sizeof(info)) == -1) {
                if (errno == EINTR || errno == EAGAIN)
                    continue;
                perror("read signalfd");
                return -1;
            }
            return 0;
        }
        if (processReadySockets(transmit, &readable, &writable) == -1)
            return -1;
    }
}

static int buildFdSets(const ServerTransmit_t *transmit, int stopFd,
                       fd_set *readable, fd_set *writable)
{
    FD_ZERO(readable);
    FD_ZERO(writable);
    FD_SET(stopFd, readable);
    FD_SET(transmit->listenerFd, readable);
    int maxFd = transmit->listenerFd > stopFd ? transmit->listenerFd : stopFd;

    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        const Connection_t *connection = &transmit->connections[i];
        if (connection->fd < 0)
            continue;
        if (hasPendingResponse(&connection->response))
            FD_SET(connection->fd, writable);
        else
            FD_SET(connection->fd, readable);
        if (connection->fd > maxFd)
            maxFd = connection->fd;
    }
    return maxFd;
}

static void dispatchNextCommand(Connection_t *connection)
{
    char line[MAX_COMMAND_LENGTH + 1];
    CommandStatus status = takeCommand(connection, line);
    if (status == COMMAND_INCOMPLETE)
        return;
    if (status == COMMAND_MALFORMED || executeRequest(line, &connection->response) == -1)
        disconnectClient(connection);
}

static int processReadySockets(ServerTransmit_t *transmit, const fd_set *readable,
                               const fd_set *writable)
{
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &transmit->connections[i];
        if (connection->fd < 0)
            continue;
        if (FD_ISSET(connection->fd, writable)) {
            ResponseStatus status = writeClient(connection);
            if (status == RESPONSE_PENDING)
                continue;
            if (status == RESPONSE_ERROR) {
                disconnectClient(connection);
                continue;
            }
        } else if (FD_ISSET(connection->fd, readable)) {
            if (readClient(connection) == -1) {
                disconnectClient(connection);
                continue;
            }
        } else {
            continue;
        }

        /* The next command may already be buffered when a reply finishes. */
        dispatchNextCommand(connection);
    }

    if (FD_ISSET(transmit->listenerFd, readable))
        return acceptClient(transmit);
    return 0;
}
