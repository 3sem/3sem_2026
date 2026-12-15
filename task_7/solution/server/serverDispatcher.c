#define _POSIX_C_SOURCE 200809L

#include "serverDispatcher.h"
#include "serverExecutor.h"

#include <errno.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/signalfd.h>
#include <unistd.h>

static int buildFdSets(const Server_t *server, int stopFd, fd_set *readable);
static int processReadySockets(Server_t *server, const fd_set *readable);
static int processCompletions(Server_t *server);

int serverLoop(Server_t *server, int stopFd)
{
    int listener = server->transmit.listenerFd;
    int completion = server->completionPipe[0];
    if (stopFd < 0 || stopFd >= FD_SETSIZE || listener < 0 || listener >= FD_SETSIZE ||
        completion < 0 || completion >= FD_SETSIZE) {
        fprintf(stderr, "Invalid descriptor for select()\n");
        return -1;
    }

    while (1) {
        fd_set readable;
        int maxFd = buildFdSets(server, stopFd, &readable);
        if (select(maxFd + 1, &readable, NULL, NULL, NULL) == -1) {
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
        if (FD_ISSET(completion, &readable) && processCompletions(server) == -1)
            return -1;
        if (processReadySockets(server, &readable) == -1)
            return -1;
    }
}

static int buildFdSets(const Server_t *server, int stopFd, fd_set *readable)
{
    int listener = server->transmit.listenerFd;
    int completion = server->completionPipe[0];
    FD_ZERO(readable);
    FD_SET(stopFd, readable);
    FD_SET(listener, readable);
    FD_SET(completion, readable);
    int maxFd = listener > stopFd ? listener : stopFd;
    if (completion > maxFd)
        maxFd = completion;

    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        const Connection_t *connection = &server->transmit.connections[i];
        if (connection->fd < 0 || connection->busy)
            continue;
        FD_SET(connection->fd, readable);
        if (connection->fd > maxFd)
            maxFd = connection->fd;
    }
    return maxFd;
}

static void dispatchNextCommand(Server_t *server, size_t index)
{
    Connection_t *connection = &server->transmit.connections[index];
    RequestTask_t *request = &server->tasks[index];
    CommandStatus status = takeCommand(connection, request->command);
    if (status == COMMAND_INCOMPLETE)
        return;
    if (status == COMMAND_MALFORMED) {
        disconnectClient(connection);
        return;
    }

    request->connectionIndex = index;
    request->socketFd = connection->fd;
    request->completionFd = server->completionPipe[1];
    Task_t task = { .function = executeRequestTask, .arg = request };
    if (submitTask(&server->pool, task) == -1) {
        perror("submitTask");
        disconnectClient(connection);
        return;
    }
    connection->busy = true;
}

static int processCompletions(Server_t *server)
{
    TaskResult_t results[MAX_CLIENTS];
    ssize_t bytes = read(server->completionPipe[0], results, sizeof(results));
    if (bytes == -1 && errno == EINTR)
        return 0;
    if (bytes <= 0 || (size_t)bytes % sizeof(results[0]) != 0) {
        fprintf(stderr, "Invalid completion pipe read\n");
        return -1;
    }

    for (size_t i = 0; i < (size_t)bytes / sizeof(results[0]); ++i) {
        size_t index = results[i].connectionIndex;
        if (index >= MAX_CLIENTS || !server->transmit.connections[index].busy)
            return -1;
        Connection_t *connection = &server->transmit.connections[index];
        connection->busy = false;
        if (results[i].status == TASK_CONNECTION_ERROR)
            disconnectClient(connection);
        else
            dispatchNextCommand(server, index);
    }
    return 0;
}

static int processReadySockets(Server_t *server, const fd_set *readable)
{
    ServerTransmit_t *transmit = &server->transmit;
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &transmit->connections[i];
        if (connection->fd < 0 || connection->busy || !FD_ISSET(connection->fd, readable))
            continue;
        if (readClient(connection) == -1)
            disconnectClient(connection);
        else
            dispatchNextCommand(server, i);
    }

    if (FD_ISSET(transmit->listenerFd, readable))
        return acceptClient(transmit);
    return 0;
}
