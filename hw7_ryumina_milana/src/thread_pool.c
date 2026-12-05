#include "thread_pool.h"
#include <stdlib.h>
#include <stdio.h>

static void *worker(void *arg) {
    ThreadPool *pool = (ThreadPool *)arg;
    while (1) {
        pthread_mutex_lock(&pool->lock);

        while (pool->task_count == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->notify, &pool->lock);
        }

        if (pool->shutdown && pool->task_count == 0) {
            pthread_mutex_unlock(&pool->lock);
            break;
        }

        Task task = pool->tasks[pool->head];
        pool->head = (pool->head + 1) % MAX_TASKS;
        pool->task_count--;

        pthread_mutex_unlock(&pool->lock);

        task.function(task.arg);
    }
    return NULL;
}

ThreadPool* thread_pool_create(int num_threads) {
    ThreadPool *pool = calloc(1, sizeof(ThreadPool));
    if (!pool) return NULL;

    pool->thread_count = num_threads > MAX_THREADS ? MAX_THREADS : num_threads;
    pthread_mutex_init(&pool->lock, NULL);
    pthread_cond_init(&pool->notify, NULL);

    for (int i = 0; i < pool->thread_count; i++) {
        pthread_create(&pool->threads[i], NULL, worker, pool);
    }
    return pool;
}

void thread_pool_add(ThreadPool *pool, void (*function)(void *), void *arg) {
    pthread_mutex_lock(&pool->lock);
    if (pool->task_count == MAX_TASKS) {
        pthread_mutex_unlock(&pool->lock);
        return;
    }
    pool->tasks[pool->tail].function = function;
    pool->tasks[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % MAX_TASKS;
    pool->task_count++;
    pthread_cond_signal(&pool->notify);
    pthread_mutex_unlock(&pool->lock);
}

void thread_pool_destroy(ThreadPool *pool) {
    pthread_mutex_lock(&pool->lock);
    pool->shutdown = true;
    pthread_cond_broadcast(&pool->notify);
    pthread_mutex_unlock(&pool->lock);

    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }
    pthread_mutex_destroy(&pool->lock);
    pthread_cond_destroy(&pool->notify);
    free(pool);
}