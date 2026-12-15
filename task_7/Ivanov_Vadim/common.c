#define _POSIX_C_SOURCE 200809L
#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

int open_fifo(const char *path, int flags)
{
    int descriptor = open(path, flags | O_NONBLOCK | O_NOFOLLOW);
    if (descriptor == -1)
        return -1;
    struct stat info;
    if (fstat(descriptor, &info) == 0 && S_ISFIFO(info.st_mode))
        return descriptor;
    close(descriptor);
    errno = EINVAL;
    return -1;
}

static int wait_ready(int descriptor, short event)
{
    struct pollfd entry = {descriptor, event, 0};
    int result = poll(&entry, 1, 10000);
    if (result == 0)
        errno = ETIMEDOUT;
    return result > 0 ? 0 : -1;
}

int write_all(int descriptor, const void *data, size_t size)
{
    const char *position = data;
    while (size > 0) {
        ssize_t count = write(descriptor, position, size);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0 && errno == EAGAIN && wait_ready(descriptor, POLLOUT) == 0)
            continue;
        if (count <= 0)
            return -1;
        position += count;
        size -= (size_t)count;
    }
    return 0;
}

ssize_t read_data(int descriptor, void *data, size_t size)
{
    for (;;) {
        ssize_t count = read(descriptor, data, size);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0 && errno == EAGAIN && wait_ready(descriptor, POLLIN) == 0)
            continue;
        return count;
    }
}
