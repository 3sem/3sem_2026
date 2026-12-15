#define _GNU_SOURCE

#include <errno.h>
#include <poll.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

enum {
    MAX_FDS = 10000,
    OPERATIONS = 100000,
    WARMUP = 1000,
    TOTAL_EVENTS = WARMUP + OPERATIONS,
    BITS_PER_WORD = sizeof(unsigned long) * CHAR_BIT
};

typedef struct {
    int nfds;
    size_t words;
    unsigned long *base;
    unsigned long *ready;
} SelectMask;

typedef struct {
    int count;
    struct pollfd fds[MAX_FDS];
    int sequence[TOTAL_EVENTS];
    SelectMask mask;
    int epollFd;
} Benchmark;

typedef int (*FindReadyFd)(Benchmark *test);

static void ensureFdLimit(void);
static void prepareEvents(Benchmark *test, int count);
static SelectMask createSelectMask(const Benchmark *test);
static int createEpoll(const Benchmark *test);

static double measure(Benchmark *test, FindReadyFd findReady);
static int pollReady(Benchmark *test);
static int selectReady(Benchmark *test);
static int epollReady(Benchmark *test);

int main(void)
{
    static Benchmark test;
    const int sizes[] = {10, 100, 1000, MAX_FDS};

    ensureFdLimit();
    srand(42);

    puts("descriptors,operations,poll_s,select_s,epoll_s");

    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        prepareEvents(&test, sizes[i]);

        double pollSeconds = measure(&test, pollReady);

        test.mask = createSelectMask(&test);
        double selectSeconds = measure(&test, selectReady);
        free(test.mask.ready);
        free(test.mask.base);

        test.epollFd = createEpoll(&test);
        double epollSeconds = measure(&test, epollReady);
        close(test.epollFd);

        printf("%d,%d,%.6f,%.6f,%.6f\n", test.count, OPERATIONS,
               pollSeconds, selectSeconds, epollSeconds);
        fflush(stdout);

        for (int j = 0; j < test.count; ++j)
            close(test.fds[j].fd);
    }

    return EXIT_SUCCESS;
}

static void fail(const char *operation)
{
    perror(operation);
    exit(EXIT_FAILURE);
}

static double now(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1)
        fail("clock_gettime");

    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void ensureFdLimit(void)
{
    enum { required = MAX_FDS + 16 };
    struct rlimit limit;

    if (getrlimit(RLIMIT_NOFILE, &limit) == -1)
        fail("getrlimit");

    if (limit.rlim_cur >= required)
        return;

    if (limit.rlim_max < required) {
        fprintf(stderr, "Need a hard limit of at least %d open files\n", required);
        exit(EXIT_FAILURE);
    }

    limit.rlim_cur = required;
    if (setrlimit(RLIMIT_NOFILE, &limit) == -1)
        fail("setrlimit");
}

static void prepareEvents(Benchmark *test, int count)
{
    test->count = count;

    for (int i = 0; i < count; ++i) {
        int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if (fd == -1)
            fail("eventfd");

        test->fds[i] = (struct pollfd){ .fd = fd, .events = POLLIN };
    }

    for (int i = 0; i < TOTAL_EVENTS; ++i)
        test->sequence[i] = rand() % count;
}

static void runIteration(Benchmark *test, FindReadyFd findReady, int index)
{
    int target = test->fds[test->sequence[index]].fd;

    if (eventfd_write(target, 1) == -1)
        fail("eventfd_write");

    int found = findReady(test);
    if (found != target) {
        fprintf(stderr, "Expected fd %d, got %d\n", target, found);
        exit(EXIT_FAILURE);
    }

    eventfd_t value;
    if (eventfd_read(found, &value) == -1)
        fail("eventfd_read");

    if (value != 1) {
        fprintf(stderr, "Unexpected event counter on fd %d\n", found);
        exit(EXIT_FAILURE);
    }
}

static double measure(Benchmark *test, FindReadyFd findReady)
{
    for (int i = 0; i < WARMUP; ++i)
        runIteration(test, findReady, i);

    double start = now();

    for (int i = WARMUP; i < TOTAL_EVENTS; ++i)
        runIteration(test, findReady, i);

    return now() - start;
}

static void checkReadyCount(const char *method, int ready)
{
    if (ready == -1)
        fail(method);

    if (ready != 1) {
        fprintf(stderr, "%s returned %d ready descriptors, expected 1\n", method, ready);
        exit(EXIT_FAILURE);
    }
}

static int pollReady(Benchmark *test)
{
    int ready = poll(test->fds, test->count, 0);
    checkReadyCount("poll", ready);

    for (int i = 0; i < test->count; ++i) {
        if (test->fds[i].revents & POLLIN)
            return test->fds[i].fd;
    }

    return -1;
}

static SelectMask createSelectMask(const Benchmark *test)
{
    int nfds = test->fds[test->count - 1].fd + 1;
    size_t words = (nfds + BITS_PER_WORD - 1) / BITS_PER_WORD;

    SelectMask mask = {
        .nfds = nfds,
        .words = words,
        .base = calloc(words, sizeof(unsigned long)),
        .ready = calloc(words, sizeof(unsigned long))
    };

    if (!mask.base || !mask.ready)
        fail("calloc");

    for (int i = 0; i < test->count; ++i) {
        int fd = test->fds[i].fd;
        mask.base[fd / BITS_PER_WORD] |= 1UL << (fd % BITS_PER_WORD);
    }

    return mask;
}

/* Linux sizes the bitmap from nfds, allowing descriptors above FD_SETSIZE. */
static int selectReady(Benchmark *test)
{
    SelectMask *mask = &test->mask;
    memcpy(mask->ready, mask->base, mask->words * sizeof(*mask->ready));

#ifdef SYS_select
    struct timeval zero = {0};
    int ready = syscall(SYS_select, mask->nfds, mask->ready, NULL, NULL, &zero);
#else
    struct timespec zero = {0};
    int ready = syscall(SYS_pselect6, mask->nfds, mask->ready, NULL, NULL, &zero, NULL);
#endif

    checkReadyCount("select", ready);

    for (size_t i = 0; i < mask->words; ++i) {
        unsigned long word = mask->ready[i];
        if (word != 0)
            return (int)i * BITS_PER_WORD + __builtin_ctzl(word);
    }

    return -1;
}

static int createEpoll(const Benchmark *test)
{
    int epollFd = epoll_create1(EPOLL_CLOEXEC);
    if (epollFd == -1)
        fail("epoll_create1");

    for (int i = 0; i < test->count; ++i) {
        int fd = test->fds[i].fd;
        struct epoll_event event = { .events = EPOLLIN, .data.fd = fd };

        if (epoll_ctl(epollFd, EPOLL_CTL_ADD, fd, &event) == -1)
            fail("epoll_ctl");
    }

    return epollFd;
}

static int epollReady(Benchmark *test)
{
    struct epoll_event events[2];
    int ready = epoll_wait(test->epollFd, events, 2, 0);
    checkReadyCount("epoll_wait", ready);

    if (events[0].events & EPOLLIN)
        return events[0].data.fd;

    return -1;
}
