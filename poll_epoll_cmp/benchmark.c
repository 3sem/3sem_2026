#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <time.h>
#include <unistd.h>

#include "benchmark.h"

uint64_t getTimeNs(void) {
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) == -1) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (uint64_t)time.tv_sec * 1000000000ULL + (uint64_t)time.tv_nsec;
}

errorCode_t cleanBenchmark(Benchmark *bench) {
    errorCode_t result = errSUCCESS;

    for (size_t i = 0; i < bench->count; ++i) {
        if (close(bench->pipes[i].readFd) == -1) {
            perror("close read");
            result = errCLOSE;
        }
        if (close(bench->pipes[i].writeFd) == -1) {
            perror("close write");
            result = errCLOSE;
        }
    }

    if (bench->epollFd != INIT_FD && close(bench->epollFd) == -1) {
        perror("close epoll");
        result = errCLOSE;
    }
    return result;
}

errorCode_t initBenchmark(Benchmark *bench, size_t count) {
    if (bench->useEpoll) {
        bench->epollFd = epoll_create1(0);
        if (bench->epollFd == INIT_FD) {
            perror("epoll_create1");
            return errEPOLL;
        }
    }

    for (size_t i = 0; i < count; ++i) {
        int fds[2];
        if (pipe(fds) == -1) {
            perror("pipe");
            return errPIPE;
        }

        bench->pipes[i] = (Pipe){ .readFd = fds[0], .writeFd = fds[1] };
        ++bench->count;
        bench->fds[i] = (struct pollfd){ .fd = fds[0], .events = POLLIN };

        if (bench->useEpoll) {
            struct epoll_event event = { .events = EPOLLIN };
            event.data.u32 = (uint32_t)i;
            if (epoll_ctl(bench->epollFd, EPOLL_CTL_ADD, fds[0], &event) == -1) {
                perror("epoll_ctl");
                return errEPOLL;
            }
        }
    }
    return errSUCCESS;
}

errorCode_t findReadyPipe(Benchmark *bench, size_t *ready) {
    if (bench->useEpoll) {
        struct epoll_event event;
        if (epoll_wait(bench->epollFd, &event, 1, 0) != 1) {
            fprintf(stderr, "epoll_wait: expected one event\n");
            return errEPOLL;
        }
        *ready = event.data.u32;
    } else {
        if (poll(bench->fds, bench->count, 0) != 1) {
            fprintf(stderr, "poll: expected one event\n");
            return errPOLL;
        }

        for (size_t i = 0; i < bench->count; ++i) {
            if (bench->fds[i].revents & POLLIN) {
                *ready = i;
            }
        }
    }
    return errSUCCESS;
}

errorCode_t runIterations(Benchmark *bench, long iterations, size_t selected) {
    for (long iteration = 0; iteration < iterations; ++iteration) {
        size_t ready = bench->count;
        errorCode_t result = findReadyPipe(bench, &ready);

        if (result != errSUCCESS) {
            return result;
        }
        if (ready != selected) {
            fprintf(stderr, "Incorrect ready descriptor\n");
            return errEVENT;
        }
    }

    return errSUCCESS;
}

errorCode_t runBenchmark(bool useEpoll, size_t count) {
    assert(count > 0 && count <= MAX_PIPES);

    Benchmark bench = { .epollFd = INIT_FD, .useEpoll = useEpoll };
    errorCode_t result = initBenchmark(&bench, count);

    if (result == errSUCCESS) {
        srand(RANDOM_SEED);
        size_t selected = (size_t)rand() % count;
        char byte = 'x';
        if (write(bench.pipes[selected].writeFd, &byte, 1) != 1) {
            perror("write warmup");
            result = errWRITE;
        } else {
            result = runIterations(&bench, WARMUP_ITERATIONS, selected);
            if (read(bench.pipes[selected].readFd, &byte, 1) != 1 || byte != 'x') {
                fprintf(stderr, "Incorrect warmup data\n");
                result = errREAD;
            }
        }
    }

    if (result == errSUCCESS) {
        srand(RANDOM_SEED);
        size_t selected = (size_t)rand() % count;
        char byte = 'x';
        if (write(bench.pipes[selected].writeFd, &byte, 1) != 1) {
            perror("write");
            result = errWRITE;
        }
        if (result == errSUCCESS) {
            uint64_t start = getTimeNs();
            result = runIterations(&bench, ITERATIONS, selected);
            uint64_t elapsed = getTimeNs() - start;

            if (read(bench.pipes[selected].readFd, &byte, 1) != 1 || byte != 'x') {
                fprintf(stderr, "Incorrect data\n");
                result = errREAD;
            }
            if (result == errSUCCESS) {
                printf("%s,%zu,%ld,%" PRIu64 ",%.3f\n", useEpoll ? "epoll" : "poll",
                       count, (long)ITERATIONS, elapsed, (double)elapsed / ITERATIONS);
            }
        }
    }

    errorCode_t cleanupResult = cleanBenchmark(&bench);
    return result == errSUCCESS ? cleanupResult : result;
}
