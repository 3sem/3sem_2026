#ifndef BENCHMARK_H
#define BENCHMARK_H

#include <stdbool.h>
#include <stddef.h>

#include "consts.h"

errorCode_t runBenchmark(bool useEpoll, size_t count, long iterations);

#endif
