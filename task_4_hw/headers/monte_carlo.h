#ifndef MONTE_CARLO_H
#define MONTE_CARLO_H

#include <stddef.h>
#include <stdint.h>

#define MAX_THREADS 8192U
#define SHARED_MAGIC UINT64_C(0x4d4f4e5445434135)
#define BLOCK_POINTS 16384U

typedef struct {
    uint64_t points;
    uint64_t hits;
} Result;

typedef struct {
    uint64_t magic;
    uint64_t points;
    uint64_t threads;
    uint64_t seed;
    uint64_t block_size;
    double worker_seconds;
    Result results[];
} SharedData;

int parseUnsigned(const char *text, uint64_t *value);
int validParameters(uint64_t points, uint64_t threads);
size_t sharedSize(uint64_t threads);
uint64_t chunkSize(uint64_t points, uint64_t threads, uint64_t index);
double monotonicTime(void);
SharedData *mapShared(int shared_fd, size_t *mapped_size);

#endif
