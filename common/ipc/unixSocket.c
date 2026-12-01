#include "unixSocket.h"

#include <stdio.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int openUnixStreamListener(const char *path, int backlog)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    int length = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (length <= 0 || (size_t)length >= sizeof(addr.sun_path)) {
        fprintf(stderr, "Invalid Unix socket path: %s\n", path);
        return -1;
    }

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
