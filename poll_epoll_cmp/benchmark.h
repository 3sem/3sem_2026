#ifndef BENCHMARK_H
#define BENCHMARK_H

#include <inttypes.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>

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
errorCode_t findReadyPipe(Benchmark *bench, size_t *ready);
errorCode_t runIterations(Benchmark *bench, long iterations, size_t selected);
errorCode_t runBenchmark(bool useEpoll, size_t count);

#endif
