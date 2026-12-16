#include "thread_pool.h"

#include <stdlib.h>

static void* Worker(void* arg)
{
    ThreadPool* pool = arg;

    while (1) {
        pthread_mutex_lock(&pool->lock);
        while (!pool->head && !pool->stop)
            pthread_cond_wait(&pool->has_task, &pool->lock);

        if (!pool->head && pool->stop) {
            pthread_mutex_unlock(&pool->lock);
            break;
        }

        Task* task = pool->head;
        pool->head = task->next;
        if (!pool->head)
            pool->tail = NULL;
        pthread_mutex_unlock(&pool->lock);

        task->func(task->arg);
        free(task);
    }
    return NULL;
}

ThreadPool* ThreadPoolCreate(int threads_count)
{
    ThreadPool* pool = calloc(1, sizeof(ThreadPool));
    if (!pool)
        return NULL;

    pool->threads = calloc(threads_count, sizeof(pthread_t));
    pthread_mutex_init(&pool->lock, NULL);
    pthread_cond_init(&pool->has_task, NULL);

    for (int i = 0; i < threads_count; i++) {
        if (pthread_create(&pool->threads[i], NULL, Worker, pool) != 0)
            break;
        pool->threads_count++;
    }

    if (pool->threads_count == 0) {
        ThreadPoolDestroy(pool);
        return NULL;
    }
    return pool;
}

int ThreadPoolAdd(ThreadPool* pool, TaskFunc func, void* arg)
{
    Task* task = malloc(sizeof(Task));
    if (!task)
        return -1;
    task->func = func;
    task->arg = arg;
    task->next = NULL;

    pthread_mutex_lock(&pool->lock);
    if (pool->tail)
        pool->tail->next = task;
    else
        pool->head = task;
    pool->tail = task;
    pthread_cond_signal(&pool->has_task);
    pthread_mutex_unlock(&pool->lock);
    return 0;
}

void ThreadPoolDestroy(ThreadPool* pool)
{
    pthread_mutex_lock(&pool->lock);
    pool->stop = 1;
    pthread_cond_broadcast(&pool->has_task);
    pthread_mutex_unlock(&pool->lock);

    for (int i = 0; i < pool->threads_count; i++)
        pthread_join(pool->threads[i], NULL);

    pthread_mutex_destroy(&pool->lock);
    pthread_cond_destroy(&pool->has_task);
    free(pool->threads);
    free(pool);
}
