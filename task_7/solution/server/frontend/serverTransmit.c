#define _GNU_SOURCE

#include "serverTransmit.h"

#include "common/ipc/unixSocket.h"
#include "../backend/serverHandler.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int initServerTransmit(ServerTransmit_t *transmit)
{
    transmit->maxFd = -1;
    FD_ZERO(&transmit->readSet);
    FD_ZERO(&transmit->writeSet);
    for (size_t i = 0; i < MAX_CLIENTS; ++i)
        transmit->connections[i] = (Connection_t){ .fd = -1, .response.fileFd = -1 };

    transmit->listenerFd = openUnixStreamListener(SOCKET_CONNECTION_PATH, MAX_CLIENTS);
    if (transmit->listenerFd == -1)
        return -1;
    if (transmit->listenerFd >= FD_SETSIZE) {
        fprintf(stderr, "Listener descriptor exceeds select() limit\n");
        destroyServerTransmit(transmit);
        return -1;
    }

    FD_SET(transmit->listenerFd, &transmit->readSet);
    transmit->maxFd = transmit->listenerFd;
    return 0;
}

static void resetResponse(ResponseState_t *response)
{
    if (response->fileFd >= 0)
        close(response->fileFd);
    *response = (ResponseState_t){ .fileFd = -1 };
}

static int disconnectClient(ServerTransmit_t *transmit, Connection_t *connection)
{
    int fd = connection->fd;
    FD_CLR(fd, &transmit->readSet);
    FD_CLR(fd, &transmit->writeSet);
    while (transmit->maxFd >= 0 && !FD_ISSET(transmit->maxFd, &transmit->readSet) &&
           !FD_ISSET(transmit->maxFd, &transmit->writeSet))
        --transmit->maxFd;

    resetResponse(&connection->response);
    connection->fd = -1;
    connection->used = 0;
    if (close(fd) == -1) {
        perror("close client");
        return -1;
    }
    return 0;
}

static int acceptClient(ServerTransmit_t *transmit)
{
    int fd = accept4(transmit->listenerFd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNABORTED)
            return 0;
        perror("accept4");
        return -1;
    }

    if (fd < FD_SETSIZE) {
        for (size_t i = 0; i < MAX_CLIENTS; ++i) {
            if (transmit->connections[i].fd != -1)
                continue;
            transmit->connections[i].fd = fd;
            FD_SET(fd, &transmit->readSet);
            if (fd > transmit->maxFd)
                transmit->maxFd = fd;
            return 0;
        }
    }

    close(fd);
    return 0;
}

static void startNextReply(ServerTransmit_t *transmit, Connection_t *connection)
{
    char *newline = memchr(connection->buffer, '\n', connection->used);
    if (!newline) {
        if (connection->used == sizeof(connection->buffer))
            disconnectClient(transmit, connection);
        return;
    }

    size_t length = (size_t)(newline - connection->buffer);
    if (memchr(connection->buffer, '\0', length)) {
        disconnectClient(transmit, connection);
        return;
    }
    *newline = '\0';
    ResponseState_t *response = &connection->response;
    ServerRequest request = parseRequest(connection->buffer);
    CommandResult_t result = handleRequest(request);
    response->fileFd = result.fileFd;
    int headerLength = formatReply(response->header, sizeof(response->header), result.reply);
    if (headerLength < 0) {
        disconnectClient(transmit, connection);
        return;
    }

    /* A single recv() may include the start of the next request. */
    connection->used -= length + 1;
    memmove(connection->buffer, newline + 1, connection->used);
    response->headerLength = (size_t)headerLength;
    response->remaining = result.reply.size;
    FD_CLR(connection->fd, &transmit->readSet);
    FD_SET(connection->fd, &transmit->writeSet);
}

static void readClient(ServerTransmit_t *transmit, Connection_t *connection)
{
    ssize_t count = recv(connection->fd, connection->buffer + connection->used,
                         sizeof(connection->buffer) - connection->used, 0);
    if (count == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return;
    if (count <= 0) {
        if (count == -1)
            perror("recv");
        disconnectClient(transmit, connection);
        return;
    }

    connection->used += (size_t)count;
    startNextReply(transmit, connection);
}

static void writeClient(ServerTransmit_t *transmit, Connection_t *connection)
{
    ResponseState_t *response = &connection->response;
    bool sendingHeader = response->headerSent < response->headerLength;
    ssize_t sent;
    if (sendingHeader) {
        sent = send(connection->fd, response->header + response->headerSent,
                    response->headerLength - response->headerSent, MSG_NOSIGNAL);
    } else {
        char chunk[64 * 1024];
        size_t size = response->remaining < sizeof(chunk) ? response->remaining : sizeof(chunk);
        ssize_t count = pread(response->fileFd, chunk, size, response->offset);
        if (count < 0 && errno == EINTR)
            return;
        if (count <= 0) {
            disconnectClient(transmit, connection);
            return;
        }
        sent = send(connection->fd, chunk, (size_t)count, MSG_NOSIGNAL);
    }
    if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return;
    if (sent <= 0) {
        disconnectClient(transmit, connection);
        return;
    }

    if (sendingHeader)
        response->headerSent += (size_t)sent;
    else {
        response->offset += sent;
        response->remaining -= (uint64_t)sent;
    }
    if (response->headerSent < response->headerLength || response->remaining > 0)
        return;

    resetResponse(&connection->response);
    FD_CLR(connection->fd, &transmit->writeSet);
    FD_SET(connection->fd, &transmit->readSet);
    startNextReply(transmit, connection);
}

int processReadySockets(ServerTransmit_t *transmit, const fd_set *readable, const fd_set *writable)
{
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &transmit->connections[i];
        if (connection->fd < 0)
            continue;
        if (FD_ISSET(connection->fd, writable))
            writeClient(transmit, connection);
        else if (FD_ISSET(connection->fd, readable))
            readClient(transmit, connection);
    }

    if (FD_ISSET(transmit->listenerFd, readable))
        return acceptClient(transmit);
    return 0;
}

int destroyServerTransmit(ServerTransmit_t *transmit)
{
    int result = 0;
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &transmit->connections[i];
        if (connection->fd >= 0 && disconnectClient(transmit, connection) == -1)
            result = -1;
    }

    if (transmit->listenerFd != -1) {
        if (unlink(SOCKET_CONNECTION_PATH) == -1 && errno != ENOENT) {
            perror(SOCKET_CONNECTION_PATH);
            result = -1;
        }
        if (close(transmit->listenerFd) == -1) {
            perror("close listener");
            result = -1;
        }
        transmit->listenerFd = -1;
    }

    FD_ZERO(&transmit->readSet);
    FD_ZERO(&transmit->writeSet);
    transmit->maxFd = -1;
    return result;
}
