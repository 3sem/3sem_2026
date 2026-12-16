#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <pthread.h>
#include <stdbool.h>

#define MAX_TASKS 128
#define MAX_THREADS 8

// заявка на выполнение, те указ на функ для выполнения и аргумент
typedef struct {
    void (*function)(void *arg);
    void *arg;
} Task; 

//сам пул потоков. для того чтобы свободный из 8ми выполнял задачу и не было очереди.
typedef struct {
    Task tasks[MAX_TASKS]; // колцевой буфер
    int task_count; // сколько задач щас в очереди
    int head;
    int tail;
    pthread_mutex_t lock; //замок, чтобы два потока одновременно не полезли менять head, tail и task_count
    pthread_cond_t notify; //звоночек, по которой спящие потоки просыпаются при появлении работы
    pthread_t threads[MAX_THREADS]; //массив ид созданных потоков. Когда pthread_create запускает новый поток, система записывает его ID в эту ячейку
    int thread_count; //фактическое количество запущенных потоков
    bool shutdown; //флаг «пора сворачиваться» (false, пока сервер работает, и true, когда вызвали thread_pool_destroy)
} ThreadPool;

ThreadPool* thread_pool_create(int num_threads);
void thread_pool_add(ThreadPool *pool, void (*function)(void *), void *arg);
void thread_pool_destroy(ThreadPool *pool);

#endif