#include "unixSocket.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int setUnixAddress(struct sockaddr_un *addr, const char *path);

int openUnixStreamListener(const char *path, int backlog)
{
    struct sockaddr_un addr = {0};
    if (setUnixAddress(&addr, path) == -1)
        return -1;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd == -1) {
        perror("socket");
        return -1;
    }
    if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror(path);
        close(fd);
        return -1;
    }
    if (listen(fd, backlog) == -1) {
        perror("listen");
        close(fd);
        unlink(path);
        return -1;
    }

    return fd;
}

int connectUnixStream(const char *path)
{
    struct sockaddr_un addr = {0};
    if (setUnixAddress(&addr, path) == -1)
        return -1;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd == -1) {
        perror("socket");
        return -1;
    }
    if (connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror(path);
        close(fd);
        return -1;
    }

    return fd;
}

int sendUnixStream(int fd, const void *data, size_t size)
{
    return sendUnixStreamWithTimeout(fd, data, size, -1);
}

int sendUnixStreamWithTimeout(int fd, const void *data, size_t size, int timeoutMs)
{
    const unsigned char *next = data;
    int flags = MSG_NOSIGNAL | (timeoutMs >= 0 ? MSG_DONTWAIT : 0);

    while (size > 0) {
        ssize_t sent = send(fd, next, size, flags);
        if (sent == -1) {
            if (errno == EINTR)
                continue;
            if (timeoutMs >= 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                struct pollfd socket = { .fd = fd, .events = POLLOUT };
                int ready = poll(&socket, 1, timeoutMs);
                if (ready > 0 || (ready < 0 && errno == EINTR))
                    continue;
                if (ready == 0)
                    errno = ETIMEDOUT;
            }
            return -1;
        }
        if (sent == 0) {
            errno = EIO;
            return -1;
        }

        next += sent;
        size -= (size_t)sent;
    }
    return 0;
}

static int setUnixAddress(struct sockaddr_un *addr, const char *path)
{
    addr->sun_family = AF_UNIX;
    int length = snprintf(addr->sun_path, sizeof(addr->sun_path), "%s", path);
    if (length <= 0 || (size_t)length >= sizeof(addr->sun_path)) {
        fprintf(stderr, "Invalid Unix socket path: %s\n", path);
        return -1;
    }
    return 0;
}
