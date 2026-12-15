#define _GNU_SOURCE

#include "serverTransmit.h"

#include "common/ipc/unixSocket.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

int initServerTransmit(ServerTransmit_t *transmit)
{
    for (size_t i = 0; i < MAX_CLIENTS; ++i)
        transmit->connections[i] = (Connection_t){ .fd = -1, .response.fileFd = -1 };

    transmit->listenerFd = openUnixStreamListener(SOCKET_CONNECTION_PATH, MAX_CLIENTS);
    if (transmit->listenerFd == -1)
        return -1;

    return 0;
}

int disconnectClient(Connection_t *connection)
{
    int fd = connection->fd;

    resetResponse(&connection->response);
    connection->fd = -1;
    connection->used = 0;
    if (close(fd) == -1) {
        perror("close client");
        return -1;
    }
    return 0;
}

int acceptClient(ServerTransmit_t *transmit)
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
            return 0;
        }
    }

    close(fd);
    return 0;
}

CommandStatus takeCommand(Connection_t *connection, char line[static MAX_COMMAND_LENGTH + 1])
{
    char *newline = memchr(connection->buffer, '\n', connection->used);
    if (!newline)
        return connection->used == sizeof(connection->buffer) ? COMMAND_MALFORMED : COMMAND_INCOMPLETE;

    size_t length = (size_t)(newline - connection->buffer);
    if (memchr(connection->buffer, '\0', length))
        return COMMAND_MALFORMED;

    memcpy(line, connection->buffer, length);
    line[length] = '\0';

    /* A single recv() may include the start of the next request. */
    connection->used -= length + 1;
    memmove(connection->buffer, newline + 1, connection->used);
    return COMMAND_READY;
}

int readClient(Connection_t *connection)
{
    ssize_t count = recv(connection->fd, connection->buffer + connection->used,
                         sizeof(connection->buffer) - connection->used, 0);
    if (count == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return 0;
    if (count <= 0) {
        if (count == -1)
            perror("recv");
        return -1;
    }

    connection->used += (size_t)count;
    return 0;
}

ResponseStatus writeClient(Connection_t *connection)
{
    ResponseStatus status = sendResponseStep(connection->fd, &connection->response);
    if (status == RESPONSE_DONE)
        resetResponse(&connection->response);
    return status;
}

int destroyServerTransmit(ServerTransmit_t *transmit)
{
    int result = 0;
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &transmit->connections[i];
        if (connection->fd >= 0 && disconnectClient(connection) == -1)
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

    return result;
}
