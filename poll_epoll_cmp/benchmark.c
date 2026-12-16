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

errorCode_t findReadyPipes(Benchmark *bench, int readyCount,
                           struct epoll_event *events, size_t *ready) {
    if (bench->useEpoll) {
        if (epoll_wait(bench->epollFd, events, readyCount, 0) != readyCount) {
            fprintf(stderr, "epoll_wait: incorrect event count\n");
            return errEPOLL;
        }
        for (int i = 0; i < readyCount; ++i) {
            ready[i] = events[i].data.u32;
        }
        return errSUCCESS;
    }

    if (poll(bench->fds, bench->count, 0) != readyCount) {
        fprintf(stderr, "poll: incorrect event count\n");
        return errPOLL;
    }
    int found = 0;
    for (size_t i = 0; i < bench->count; ++i) {
        if (bench->fds[i].revents & POLLIN) {
            ready[found++] = i;
            if (found == readyCount) {
                return errSUCCESS;
            }
        }
    }
    fprintf(stderr, "poll: no readable pipe\n");
    return errEVENT;
}

void prepareGroups(size_t *groups, size_t count, size_t readyCount) {
    size_t indices[count];
    for (size_t i = 0; i < count; ++i) {
        indices[i] = i;
    }

    srand(RANDOM_SEED);
    for (int iteration = 0; iteration < ITERATIONS; ++iteration) {
        for (size_t i = 0; i < readyCount; ++i) {
            size_t selected = i + (size_t)rand() % (count - i);
            size_t index = indices[selected];
            indices[selected] = indices[i];
            indices[i] = index;
            *groups++ = index;
        }
    }
}

errorCode_t runIterations(Benchmark *bench, int readyCount, const size_t *groups,
                          int iterations) {
    size_t ready[readyCount];
    struct epoll_event events[readyCount];
    bool written[MAX_PIPES] = {false};

    for (int iteration = 0; iteration < iterations; ++iteration) {
        char byte = 'x';
        for (int i = 0; i < readyCount; ++i) {
            size_t index = *groups++;
            if (write(bench->pipes[index].writeFd, &byte, 1) != 1) {
                perror("write");
                return errWRITE;
            }
            written[index] = true;
        }

        errorCode_t result = findReadyPipes(bench, readyCount, events, ready);
        if (result != errSUCCESS) {
            return result;
        }

        for (int i = 0; i < readyCount; ++i) {
            size_t index = ready[i];
            if (index >= bench->count || !written[index]) {
                fprintf(stderr, "Incorrect ready descriptor\n");
                return errEVENT;
            }
            written[index] = false;
            if (read(bench->pipes[index].readFd, &byte, 1) != 1 || byte != 'x') {
                fprintf(stderr, "Incorrect data\n");
                return errREAD;
            }
        }
    }

    return errSUCCESS;
}

errorCode_t runBenchmark(bool useEpoll, size_t count, size_t readyCount,
                         const size_t *groups) {
    Benchmark bench = { .epollFd = INIT_FD, .useEpoll = useEpoll };
    errorCode_t result = initBenchmark(&bench, count);

    if (result == errSUCCESS) {
        result = runIterations(&bench, (int)readyCount, groups, WARMUP_ITERATIONS);
    }

    if (result == errSUCCESS) {
        uint64_t start = getTimeNs();
        result = runIterations(&bench, (int)readyCount, groups, ITERATIONS);
        uint64_t elapsed = getTimeNs() - start;

        if (result == errSUCCESS) {
            printf("%s,%zu,%zu,%d,%" PRIu64 ",%.3f\n",
                   useEpoll ? "epoll" : "poll", count, readyCount,
                   ITERATIONS, elapsed, (double)elapsed / ITERATIONS);
        }
    }

    errorCode_t cleanupResult = cleanBenchmark(&bench);
    return result == errSUCCESS ? cleanupResult : result;
}

errorCode_t runComparison(size_t count, size_t readyCount) {
    assert(count > 0 && count <= MAX_PIPES);
    assert(readyCount > 0 && readyCount <= count);

    size_t *groups = malloc(ITERATIONS * readyCount * sizeof(*groups));
    if (!groups) {
        perror("malloc groups");
        return errALLOC;
    }
    prepareGroups(groups, count, readyCount);

    errorCode_t result = errSUCCESS;
    for (int repeat = 0; repeat < REPEATS; ++repeat) {
        bool firstEpoll = repeat % 2 != 0;
        result = runBenchmark(firstEpoll, count, readyCount, groups);
        if (result != errSUCCESS) {
            break;
        }
        result = runBenchmark(!firstEpoll, count, readyCount, groups);
        if (result != errSUCCESS) {
            break;
        }
    }
    free(groups);
    return result;
}
