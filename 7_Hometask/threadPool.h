#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <stddef.h>
#include <stdbool.h>
#include <pthread.h>

#include "consts.h"

typedef struct Client Client;

typedef struct {
    Client *client;
    char filename[MAX_COMMAND_LENGTH];
} FileTask;

typedef struct {
    FileTask tasks[POOL_QUEUE_SIZE];
    size_t head;
    size_t taskCount;
} TasksQueue;

typedef struct {
    TasksQueue queue;

    pthread_t workers[POOL_THREAD_COUNT];
    size_t workerCount;

    pthread_mutex_t mutex;
    pthread_cond_t hasTasks;

    bool stopPool;
} ThreadPool;

errorCode_t taskQueuePush(TasksQueue *queue, const FileTask *task);

errorCode_t taskQueuePop(TasksQueue *queue, FileTask *task);

void *poolWorker(void *argument);

errorCode_t initThreadPool(ThreadPool *pool);

errorCode_t cleanThreadPool(ThreadPool *pool);

errorCode_t addPoolTask(ThreadPool *pool, const FileTask *task);

#endif
