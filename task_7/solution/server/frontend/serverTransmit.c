#define _GNU_SOURCE

#include "serverTransmit.h"

#include "common/ipc/unixSocket.h"

#include <errno.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

int initServerTransmit(ServerTransmit_t *transmit)
{
    transmit->maxFd = -1;
    FD_ZERO(&transmit->readSet);
    for (size_t i = 0; i < MAX_CLIENTS; ++i)
        transmit->connections[i] = (Connection_t){ .fd = -1 };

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

static int disconnectClient(ServerTransmit_t *transmit, Connection_t *connection)
{
    int fd = connection->fd;
    FD_CLR(fd, &transmit->readSet);
    while (transmit->maxFd >= 0 && !FD_ISSET(transmit->maxFd, &transmit->readSet))
        --transmit->maxFd;

    connection->fd = -1;
    connection->used = 0;
    connection->busy = false;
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

static void readClient(ServerTransmit_t *transmit, Connection_t *connection)
{
    char data[MAX_COMMAND_LENGTH + 1];
    ssize_t count = recv(connection->fd, data, sizeof(data), 0);
    if (count == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return;
    if (count <= 0) {
        if (count == -1)
            perror("recv");
        disconnectClient(transmit, connection);
        return;
    }

    for (ssize_t i = 0; i < count; ++i) {
        if (data[i] == '\n') {
            connection->buffer[connection->used] = '\0';
            ServerRequest request = parseRequest(connection->buffer);
            if (request.command == COM_INVALID)
                fprintf(stderr, "Client %d: invalid request\n", connection->fd);
            else
                printf("Client %d: %s\n", connection->fd, connection->buffer);
            fflush(stdout);
            connection->used = 0;
        } else if (data[i] == '\0' || connection->used == MAX_COMMAND_LENGTH) {
            disconnectClient(transmit, connection);
            return;
        } else {
            connection->buffer[connection->used++] = data[i];
        }
    }
}

int processReadySockets(ServerTransmit_t *transmit, const fd_set *ready)
{
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        Connection_t *connection = &transmit->connections[i];
        if (connection->fd >= 0 && FD_ISSET(connection->fd, ready))
            readClient(transmit, connection);
    }

    if (FD_ISSET(transmit->listenerFd, ready))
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
    transmit->maxFd = -1;
    return result;
}
