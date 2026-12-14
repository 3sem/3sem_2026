#define _POSIX_C_SOURCE 200809L

#include "server/fifo.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

int open_client_fifo(const char* path) {
    const int fd = open(path, O_RDWR);
    if (fd == -1) {
        perror(path);
        return -1;
    }

    struct stat status;
    if (fstat(fd, &status) == -1) {
        perror(path);
        close(fd);
        return -1;
    }
    if (!S_ISFIFO(status.st_mode)) {
        fprintf(stderr, "%s: expected a FIFO\n", path);
        close(fd);
        return -1;
    }
    return fd;
}

bool write_all(int fd,
               const char* data,
               size_t size) {
    while (size > 0) {
        const ssize_t written = write(fd, data, size);
        if (written == -1 && errno == EINTR)
            continue;
        if (written <= 0)
            return false;
        data += written;
        size -= (size_t)written;
    }

    return true;
}
