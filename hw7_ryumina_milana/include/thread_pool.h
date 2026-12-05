#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <pthread.h>
#include <stdbool.h>

#define MAX_TASKS 128
#define MAX_THREADS 8

typedef struct {
    void (*function)(void *arg);
    void *arg;
} Task;

typedef struct {
    Task tasks[MAX_TASKS];
    int task_count;
    int head;
    int tail;
    pthread_mutex_t lock;
    pthread_cond_t notify;
    pthread_t threads[MAX_THREADS];
    int thread_count;
    bool shutdown;
} ThreadPool;

ThreadPool* thread_pool_create(int num_threads);
void thread_pool_add(ThreadPool *pool, void (*function)(void *), void *arg);
void thread_pool_destroy(ThreadPool *pool);

#endif