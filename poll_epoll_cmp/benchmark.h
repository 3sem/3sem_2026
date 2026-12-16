#ifndef BENCHMARK_H
#define BENCHMARK_H

#include <inttypes.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/epoll.h>

#include "consts.h"

typedef struct {
    int readFd;
    int writeFd;
} Pipe;

typedef struct {
    Pipe pipes[MAX_PIPES];
    struct pollfd fds[MAX_PIPES];
    size_t count;
    int epollFd;
    bool useEpoll;
} Benchmark;

uint64_t getTimeNs(void);
errorCode_t cleanBenchmark(Benchmark *bench);
errorCode_t initBenchmark(Benchmark *bench, size_t count);
errorCode_t findReadyPipes(Benchmark *bench, int readyCount,
                           struct epoll_event *events, size_t *ready);
void prepareGroups(size_t *groups, size_t count, size_t readyCount);
errorCode_t runIterations(Benchmark *bench, int readyCount, const size_t *groups,
                          int iterations);
errorCode_t runBenchmark(bool useEpoll, size_t count, size_t readyCount,
                         const size_t *groups);
errorCode_t runComparison(size_t count, size_t readyCount);

#endif
