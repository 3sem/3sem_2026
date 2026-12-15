#include "threadsPool.h"

#include <errno.h>
#include <stdlib.h>

static void *workerRoutine(void *arg);

int initThreadsPool(ThreadsPool_t *pool, size_t threadCount, size_t queueCapacity)
{
    if (!pool || threadCount == 0 || queueCapacity == 0) {
        errno = EINVAL;
        return -1;
    }

    *pool = (ThreadsPool_t){0};
    if (initTaskQueue(&pool->queue, queueCapacity) == -1)
        return -1;

    pool->threads = calloc(threadCount, sizeof(*pool->threads));
    if (!pool->threads) {
        destroyTaskQueue(&pool->queue);
        return -1;
    }

    int error = pthread_mutex_init(&pool->mutex, NULL);
    if (error != 0)
        goto freeThreads;

    error = pthread_cond_init(&pool->taskAvailable, NULL);
    if (error != 0)
        goto destroyMutex;

    while (pool->threadCount < threadCount) {
        pthread_t *thread = &pool->threads[pool->threadCount];
        error = pthread_create(thread, NULL, workerRoutine, pool);
        if (error != 0) {
            destroyThreadsPool(pool);
            errno = error;
            return -1;
        }
        ++pool->threadCount;
    }
    return 0;

destroyMutex:
    pthread_mutex_destroy(&pool->mutex);
freeThreads:
    free(pool->threads);
    pool->threads = NULL;
    destroyTaskQueue(&pool->queue);
    errno = error;
    return -1;
}

int submitTask(ThreadsPool_t *pool, Task_t task)
{
    if (!pool || !task.function) {
        errno = EINVAL;
        return -1;
    }

    int error = pthread_mutex_lock(&pool->mutex);
    if (error != 0) {
        errno = error;
        return -1;
    }

    if (pool->stopping)
        error = ECANCELED;
    else if (!pushTask(&pool->queue, task))
        error = EAGAIN;
    else
        pthread_cond_signal(&pool->taskAvailable);

    pthread_mutex_unlock(&pool->mutex);
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

void destroyThreadsPool(ThreadsPool_t *pool)
{
    pthread_mutex_lock(&pool->mutex);
    pool->stopping = true;
    pthread_cond_broadcast(&pool->taskAvailable);
    pthread_mutex_unlock(&pool->mutex);

    for (size_t i = 0; i < pool->threadCount; ++i)
        pthread_join(pool->threads[i], NULL);

    pthread_cond_destroy(&pool->taskAvailable);
    pthread_mutex_destroy(&pool->mutex);
    free(pool->threads);
    destroyTaskQueue(&pool->queue);
    *pool = (ThreadsPool_t){0};
}

static void *workerRoutine(void *arg)
{
    ThreadsPool_t *pool = arg;
    while (true) {
        Task_t task;
        pthread_mutex_lock(&pool->mutex);
        while (isTaskQueueEmpty(&pool->queue) && !pool->stopping)
            pthread_cond_wait(&pool->taskAvailable, &pool->mutex);

        bool hasTask = popTask(&pool->queue, &task);
        pthread_mutex_unlock(&pool->mutex);

        if (!hasTask)
            return NULL;
        task.function(task.arg);
    }
}
