#include "common.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

void die(const char *what)
{
    perror(what);
    exit(1);
}

/* Ждём сигнал из набора. timeout_sec == 0 - ждать сколько угодно. */
int wait_signal(const sigset_t *set, siginfo_t *info, int timeout_sec)
{
    for (;;) {
        int sig;

        if (timeout_sec > 0) {
            struct timespec ts = { .tv_sec = timeout_sec };
            sig = sigtimedwait(set, info, &ts);
        } else {
            sig = sigwaitinfo(set, info);
        }
        if (sig < 0 && errno == EINTR)
            continue;
        return sig;
    }
}

void send_signal(pid_t pid, int sig, int value)
{
    union sigval v = { .sival_int = value };

    if (sigqueue(pid, sig, v) < 0)
        die("sigqueue");
}

size_t read_full(int fd, void *buf, size_t n)
{
    size_t done = 0;

    while (done < n) {
        ssize_t r = read(fd, (char *)buf + done, n - done);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            die("read");
        }
        if (r == 0)
            break;
        done += r;
    }
    return done;
}

void write_full(int fd, const void *buf, size_t n)
{
    size_t done = 0;

    while (done < n) {
        ssize_t w = write(fd, (const char *)buf + done, n - done);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            die("write");
        }
        done += w;
    }
}
