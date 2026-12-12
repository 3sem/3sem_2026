#ifndef THREADS_POOL
#define THREADS_POOL

#include <pthread.h>
#include <stddef.h>

typedef struct {
    pthread_t *threads;
    size_t threadCount;
} ThreadsPool_t;
#endif /* THREADS_POOL */
