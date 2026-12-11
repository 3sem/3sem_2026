#include "common.h"

#include <errno.h>
#include <poll.h>
#include <unistd.h>

int WriteAll(int fd, const void* buf, size_t size)
{
    const char* p = buf;
    while (size > 0) {
        ssize_t n = write(fd, p, size);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN) {
                struct pollfd pfd = {fd, POLLOUT, 0};
                if (poll(&pfd, 1, WRITE_TIMEOUT_MS) == 0)
                    return -1;
                continue;
            }
            return -1;
        }
        p += n;
        size -= n;
    }
    return 0;
}

static int WaitReadable(int fd, int timeout_ms)
{
    struct pollfd pfd = {fd, POLLIN, 0};
    int ret;
    do {
        ret = poll(&pfd, 1, timeout_ms);
    } while (ret < 0 && errno == EINTR);
    return ret > 0 ? 0 : -1;
}

ssize_t ReadLine(int fd, char* buf, size_t size, int timeout_ms)
{
    size_t len = 0;
    while (len + 1 < size) {
        if (WaitReadable(fd, timeout_ms) < 0)
            return -1;
        ssize_t n = read(fd, buf + len, 1);
        if (n <= 0) {
            if (n < 0 && (errno == EINTR || errno == EAGAIN))
                continue;
            return -1;
        }
        if (buf[len] == '\n') {
            buf[len] = '\0';
            return len;
        }
        len++;
    }
    return -1;
}

int ReadExact(int fd, void* buf, size_t size, int timeout_ms)
{
    char* p = buf;
    while (size > 0) {
        if (WaitReadable(fd, timeout_ms) < 0)
            return -1;
        ssize_t n = read(fd, p, size);
        if (n <= 0) {
            if (n < 0 && (errno == EINTR || errno == EAGAIN))
                continue;
            return -1;
        }
        p += n;
        size -= n;
    }
    return 0;
}
