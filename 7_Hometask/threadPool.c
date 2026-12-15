#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "threadPool.h"
#include "server.h"

errorCode_t initThreadPool(ThreadPool *pool) {
    assert(pool);

    *pool = (ThreadPool){0};
    int error = pthread_mutex_init(&pool->mutex, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_init: %s\n", strerror(error));
        return errTHREAD;
    }

    error = pthread_cond_init(&pool->hasTasks, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_cond_init: %s\n", strerror(error));
        pthread_mutex_destroy(&pool->mutex);
        return errTHREAD;
    }

    for (size_t i = 0; i < POOL_THREAD_COUNT; ++i) {
        error = pthread_create(&pool->workers[i], NULL, poolWorker, pool);
        if (error != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(error));
            cleanThreadPool(pool);
            return errTHREAD;
        }
        ++pool->workerCount;
    }
    return errSUCCESS;
}

errorCode_t cleanThreadPool(ThreadPool *pool) {
    assert(pool);

    pthread_mutex_lock(&pool->mutex);
    pool->stopPool = true;
    pthread_cond_broadcast(&pool->hasTasks);
    pthread_mutex_unlock(&pool->mutex);

    errorCode_t result = errSUCCESS;
    for (size_t i = 0; i < pool->workerCount; ++i) {
        int error = pthread_join(pool->workers[i], NULL);
        if (error != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(error));
            result = errTHREAD;
        }
    }
    pool->workerCount = 0;

    int error = pthread_cond_destroy(&pool->hasTasks);
    if (error != 0) {
        fprintf(stderr, "pthread_cond_destroy: %s\n", strerror(error));
        result = errTHREAD;
    }
    error = pthread_mutex_destroy(&pool->mutex);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_destroy: %s\n", strerror(error));
        result = errTHREAD;
    }

    return result;
}

errorCode_t addPoolTask(ThreadPool *pool, const FileTask *task) {
    assert(pool);
    assert(task);
    assert(task->client);

    int error = pthread_mutex_lock(&pool->mutex);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_lock: %s\n", strerror(error));
        return errTHREAD;
    }

    errorCode_t result = pool->stopPool ? errPOOL_STOPPED : taskQueuePush(&pool->queue, task);
    if (result == errSUCCESS) {
        ++task->client->pendingTaskCount;
        error = pthread_cond_signal(&pool->hasTasks);
        if (error != 0) {
            fprintf(stderr, "pthread_cond_signal: %s\n", strerror(error));
            result = errTHREAD;
        }
    }

    error = pthread_mutex_unlock(&pool->mutex);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_unlock: %s\n", strerror(error));
        result = errTHREAD;
    }
    return result;
}

errorCode_t taskQueuePush(TasksQueue *queue, const FileTask *task) {
    assert(queue);
    assert(task);

    if (queue->taskCount == POOL_QUEUE_SIZE) {
        return errQUEUE_FULL;
    }

    size_t tail = (queue->head + queue->taskCount) % POOL_QUEUE_SIZE;
    queue->tasks[tail] = *task;
    ++queue->taskCount;
    return errSUCCESS;
}

errorCode_t taskQueuePop(TasksQueue *queue, FileTask *task) {
    assert(queue);
    assert(task);

    if (queue->taskCount == 0) {
        return errQUEUE_EMPTY;
    }

    *task = queue->tasks[queue->head];
    queue->head = (queue->head + 1) % POOL_QUEUE_SIZE;
    --queue->taskCount;
    return errSUCCESS;
}

void *poolWorker(void *argument) {
    ThreadPool *pool = argument;
    assert(pool);

    while (1) {
        pthread_mutex_lock(&pool->mutex);
        while (pool->queue.taskCount == 0 && !pool->stopPool) {
            pthread_cond_wait(&pool->hasTasks, &pool->mutex);
        }
        if (pool->queue.taskCount == 0 && pool->stopPool) {
            pthread_mutex_unlock(&pool->mutex);
            return NULL;
        }

        FileTask task;
        taskQueuePop(&pool->queue, &task);
        pthread_mutex_unlock(&pool->mutex);

        errorCode_t result = sendFile(task.client->rxFd, task.filename);
        if (result != errSUCCESS) {
            fprintf(stderr, "File transfer failed: %d\n", result);
        }
        pthread_mutex_lock(&pool->mutex);
        --task.client->pendingTaskCount;
        pthread_mutex_unlock(&pool->mutex);
    }
}
