#ifndef THPOOL_H
#define THPOOL_H

typedef struct threadpool_t* threadpool;

threadpool thpool_init(int num_threads, int queue_size);
int thpool_add_work(threadpool pool, void (*function)(void*), void* arg);
void thpool_destroy(threadpool pool);

#endif
