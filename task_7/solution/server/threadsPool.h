#ifndef THREADS_POOL_H
#define THREADS_POOL_H

#include "tasks/taskQueue.h"

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    pthread_t *threads;
    size_t threadCount;

    TaskQueue_t queue;
    pthread_mutex_t mutex;
    pthread_cond_t taskAvailable;
    bool stopping;
} ThreadsPool_t;

/* Keep the pool at the same address until all workers have joined. */
int initThreadsPool(ThreadsPool_t *pool, size_t threadCount, size_t queueCapacity);
/* Copies task, borrowing task.arg until completion. Returns 0 on acceptance,
 * or -1 with errno set (EAGAIN if full, ECANCELED if stopping, EINVAL if invalid). */
int submitTask(ThreadsPool_t *pool, Task_t task);
/* Stop external producers before destroying the pool. Drains accepted tasks. */
void destroyThreadsPool(ThreadsPool_t *pool);

#endif /* THREADS_POOL_H */
