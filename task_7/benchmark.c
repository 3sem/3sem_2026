#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <poll.h>
#include <sys/select.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <stdint.h>
#include <time.h>

#define RUNS 100000

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static int compare(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static int measure(int n)
{
    struct pollfd *p = calloc(n, sizeof(*p));
    if (!p) return -1;
    int ep = epoll_create1(0), opened = 0, result = -1;
    fd_set base;
    FD_ZERO(&base);
    int max = 0;
    if (ep < 0) goto done;
    for (int i = 0; i < n; i++) {
        int fd = eventfd(0, EFD_NONBLOCK);
        if (fd < 0) goto done;
        p[i].fd = fd;
        p[i].events = POLLIN;
        opened++;
        if (fd >= FD_SETSIZE) {
            fprintf(stderr, "select: FD_SETSIZE exceeded\n");
            goto done;
        }
        FD_SET(fd, &base);
        if (fd > max) max = fd;
        struct epoll_event event = {0};
        event.events = EPOLLIN;
        event.data.fd = fd;
        if (epoll_ctl(ep, EPOLL_CTL_ADD, fd, &event) < 0) goto done;
    }
    uint64_t one = 1;
    if (write(p[n-1].fd, &one, sizeof(one)) != sizeof(one)) goto done;
    double times[3][5];
    for (int s = -1; s < 5; s++) {
        for (int j = 0; j < 3; j++) {
            int method = (j + s + 3) % 3;
            int runs = s < 0 ? 1000 : RUNS;
            double start = now();
            for (int i = 0; i < runs; i++) {
                int ready;
                if (method == 0) ready = poll(p, n, 0);
                else if (method == 1) {
                    fd_set set = base;
                    struct timeval timeout = {0, 0};
                    ready = select(max + 1, &set, NULL, NULL, &timeout);
                } else {
                    struct epoll_event event;
                    ready = epoll_wait(ep, &event, 1, 0);
                }
                if (ready != 1) goto done;
            }
            double elapsed = (now() - start) * 1e6 / runs;
            if (s >= 0) times[method][s] = elapsed;
        }
    }
    printf("%d", n);
    for (int j = 0; j < 3; j++) {
        qsort(times[j], 5, sizeof(double), compare);
        printf("\t%.3f", times[j][2]);
    }
    puts("");
    result = 0;
done:
    for (int i = 0; i < opened; i++) close(p[i].fd);
    if (ep >= 0) close(ep);
    free(p);
    return result;
}

int main(void)
{
    puts("Descriptors\tpoll (us)\tselect (us)\tepoll (us)");
    for (int n = 10; n <= 1000; n *= 10)
        if (measure(n) < 0) { fprintf(stderr, "Benchmark failed\n"); return 1; }
    return 0;
}
