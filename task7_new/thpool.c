#include "thpool.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdbool.h>

typedef struct {
    void (*function)(void*);
    void* arg;
} task_t;

struct threadpool_t {
    pthread_mutex_t lock;
    pthread_cond_t notify;
    pthread_t* threads;
    task_t* queue;
    int thread_count;
    int queue_size;
    int head;
    int tail;
    int count;
    bool shutdown;
};

static void* worker_thread(void* arg) {
    threadpool pool = (threadpool)arg;
    while (true) {
        pthread_mutex_lock(&pool->lock);

        while (pool->count == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->notify, &pool->lock);
        }

        if (pool->shutdown && pool->count == 0) {
            pthread_mutex_unlock(&pool->lock);
            break;
        }

        task_t task = pool->queue[pool->head];
        pool->head = (pool->head + 1) % pool->queue_size;
        pool->count--;

        pthread_mutex_unlock(&pool->lock);

        (*(task.function))(task.arg);
    }
    return NULL;
}

threadpool thpool_init(int num_threads, int queue_size) {
    threadpool pool = malloc(sizeof(struct threadpool_t));
    if (!pool) return NULL;

    pool->thread_count = num_threads;
    pool->queue_size = queue_size;
    pool->head = pool->tail = pool->count = 0;
    pool->shutdown = false;

    pool->threads = malloc(sizeof(pthread_t) * (size_t)num_threads);
    pool->queue = malloc(sizeof(task_t) * (size_t)queue_size);

    pthread_mutex_init(&pool->lock, NULL);
    pthread_cond_init(&pool->notify, NULL);

    for (int i = 0; i < num_threads; i++) {
        pthread_create(&pool->threads[i], NULL, worker_thread, pool);
    }
    return pool;
}

int thpool_add_work(threadpool pool, void (*function)(void*), void* arg) {
    pthread_mutex_lock(&pool->lock);
    if (pool->count == pool->queue_size || pool->shutdown) {
        pthread_mutex_unlock(&pool->lock);
        return -1;
    }

    pool->queue[pool->tail].function = function;
    pool->queue[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % pool->queue_size;
    pool->count++;

    pthread_cond_signal(&pool->notify);
    pthread_mutex_unlock(&pool->lock);
    return 0;
}

void thpool_destroy(threadpool pool) {
    if (!pool) return;

    pthread_mutex_lock(&pool->lock);
    pool->shutdown = true;
    pthread_cond_broadcast(&pool->notify);
    pthread_mutex_unlock(&pool->lock);

    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    free(pool->threads);
    free(pool->queue);
    pthread_mutex_destroy(&pool->lock);
    pthread_cond_destroy(&pool->notify);
    free(pool);
}
