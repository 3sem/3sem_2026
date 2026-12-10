#include "monte_carlo.h"

#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define RANDOM_STEP UINT64_C(0x9e3779b97f4a7c15)

typedef struct {
    uint64_t first_point;
    uint64_t points;
    uint64_t seed;
    _Atomic uint64_t *next_point;
    Result *result;
} ThreadData;

/* SplitMix64: private state; two successive outputs form one (x, y) point. */
static double nextUniform(uint64_t *state)
{
    *state += RANDOM_STEP;
    uint64_t value = *state;
    value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
    value ^= value >> 31;
    return (double)(value >> 11) * 0x1.0p-53;
}

static uint64_t countRange(uint64_t seed, uint64_t first_point, uint64_t points)
{
    uint64_t state = seed + 2 * first_point * RANDOM_STEP;
    uint64_t hits = 0;
    for (uint64_t point = 0; point < points; ++point) {
        double x = nextUniform(&state);
        double y = nextUniform(&state);
        hits += (y < x * x);
    }
    return hits;
}

static void *countHits(void *argument)
{
    const ThreadData *data = argument;
    *data->result = (Result){.points = data->points,
                            .hits = countRange(data->seed, data->first_point, data->points)};
    return NULL;
}

static void *countBlocks(void *argument)
{
    const ThreadData *data = argument;
    Result result = {0};
    for (;;) {
        uint64_t first = atomic_fetch_add_explicit(data->next_point, BLOCK_POINTS, memory_order_relaxed);
        if (first >= data->points) {
            break;
        }
        uint64_t remaining = data->points - first;
        uint64_t count = remaining < BLOCK_POINTS ? remaining : BLOCK_POINTS;
        result.hits += countRange(data->seed, first, count);
        result.points += count;
    }
    *data->result = result;
    return NULL;
}

int main(int argc, char **argv)
{
    uint64_t descriptor;
    if (argc != 2 || parseUnsigned(argv[1], &descriptor) != 0 || descriptor > INT_MAX) {
        fprintf(stderr, "Usage: %s SHARED_FD (launched by program_b)\n", argv[0]);
        return EXIT_FAILURE;
    }
    size_t mapped_size;
    SharedData *shared = mapShared((int)descriptor, &mapped_size);
    close((int)descriptor);
    if (shared == NULL) {
        return EXIT_FAILURE;
    }
    size_t thread_count = (size_t)shared->threads;
    pthread_t *thread_ids = calloc(thread_count, sizeof(*thread_ids));
    ThreadData *thread_data = calloc(thread_count, sizeof(*thread_data));
    if (thread_ids == NULL || thread_data == NULL) {
        perror("calloc");
        free(thread_ids);
        free(thread_data);
        munmap(shared, mapped_size);
        return EXIT_FAILURE;
    }
    uint64_t first_point = 0;
    _Atomic uint64_t next_point = 0;
    void *(*worker)(void *) = shared->block_size ? countBlocks : countHits;
    for (size_t index = 0; index < thread_count; ++index) {
        thread_data[index] = (ThreadData){
            .first_point = first_point,
            .points = shared->block_size ? shared->points : chunkSize(shared->points, shared->threads, index),
            .seed = shared->seed,
            .next_point = &next_point,
            .result = &shared->results[index],
        };
        if (!shared->block_size) {
            first_point += thread_data[index].points;
        }
    }

    double started = monotonicTime();
    size_t created = 0;
    int status = EXIT_SUCCESS;
    for (; created < thread_count; ++created) {
        int error = pthread_create(&thread_ids[created], NULL, worker, &thread_data[created]);
        if (error != 0) {
            fprintf(stderr, "pthread_create (%zu/%zu): %s\n",
                    created, thread_count, strerror(error));
            status = EXIT_FAILURE;
            break;
        }
    }
    for (size_t index = 0; index < created; ++index) {
        int error = pthread_join(thread_ids[index], NULL);
        if (error != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(error));
            /* Do not free storage potentially still used by a live worker. */
            _Exit(EXIT_FAILURE);
        }
    }
    shared->worker_seconds = monotonicTime() - started;
    free(thread_data);
    free(thread_ids);
    if (munmap(shared, mapped_size) == -1) {
        perror("munmap");
        status = EXIT_FAILURE;
    }
    return status;
}
