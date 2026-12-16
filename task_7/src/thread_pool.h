#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <pthread.h>

typedef void (*TaskFunc)(void* arg);

typedef struct Task {
    TaskFunc func;
    void* arg;
    struct Task* next;
} Task;

typedef struct {
    pthread_t* threads;
    int threads_count;
    Task* head;
    Task* tail;
    pthread_mutex_t lock;
    pthread_cond_t has_task;
    int stop;
} ThreadPool;

ThreadPool* ThreadPoolCreate(int threads_count);
int ThreadPoolAdd(ThreadPool* pool, TaskFunc func, void* arg);
void ThreadPoolDestroy(ThreadPool* pool);

#endif
