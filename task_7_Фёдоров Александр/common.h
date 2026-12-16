#ifndef COMMON_H
#define COMMON_H
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define LINE 512
#define LIMIT 64
#define TIMEOUT 5000

static inline void fail(const char *s) { perror(s); exit(1); }

static inline double monotonic(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static inline int wait_fd(int fd, short events)
{
    struct pollfd p = {fd, events, 0};
    int n = poll(&p, 1, TIMEOUT);
    if (n > 0 && (p.revents & events)) return 0;
    if (n == 0) errno = ETIMEDOUT;
    else if (n > 0) errno = EPIPE;
    return -1;
}

static inline int send_all(int fd, const void *data, size_t size)
{
    const char *p = data;
    double deadline = monotonic() + TIMEOUT / 1000.0;
    while (size) {
        if (monotonic() >= deadline) { errno = ETIMEDOUT; return -1; }
        ssize_t n = write(fd, p, size);
        if (n > 0) { p += n; size -= (size_t)n; }
        else if (n < 0 && errno == EINTR) return -1;
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (wait_fd(fd, POLLOUT)) return -1;
        } else return -1;
    }
    return 0;
}

static inline ssize_t receive(int fd, void *data, size_t size)
{
    for (;;) {
        if (wait_fd(fd, POLLIN)) return -1;
        ssize_t n = read(fd, data, size);
        if (n >= 0) return n;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return -1;
    }
}

static inline int read_line(int fd, char *line)
{
    for (size_t i = 0; i < LINE - 1; ++i) {
        if (receive(fd, line + i, 1) != 1) return -1;
        if (line[i] == '\n') { line[i] = 0; return 0; }
    }
    errno = EMSGSIZE;
    return -1;
}

static inline int fifo_open(const char *path)
{
    int fd = open(path, O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    struct stat s;
    if (fd < 0) return -1;
    if (fstat(fd, &s) || !S_ISFIFO(s.st_mode) || s.st_uid != getuid()) {
        close(fd); errno = EINVAL; return -1;
    }
    return fd;
}

static inline int filename_ok(const char *name)
{
    return *name && strlen(name) <= 255 && !strchr(name, '/') &&
           !strpbrk(name, " \t\r\n") && strcmp(name, ".") && strcmp(name, "..");
}
#endif
