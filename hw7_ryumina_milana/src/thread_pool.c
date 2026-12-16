#include "thread_pool.h"
#include <stdlib.h>
#include <stdio.h>

void *worker(void *arg) { //бесконечный цикл жизни каждого потока-рабочего
    ThreadPool *pool = (ThreadPool *)arg;
    while (1) {
        pthread_mutex_lock(&pool->lock); //Захватывает мьютекс lock

        while (pool->task_count == 0 && !pool->shutdown) { //Если задач нет (task_count == 0) и сервер не выключается (!shutdown), поток засыпает 
            pthread_cond_wait(&pool->notify, &pool->lock);
        }

        if (pool->shutdown && pool->task_count == 0) { //Проверяет, не пора ли завершаться
            pthread_mutex_unlock(&pool->lock);
            break;
        }

        //Достаёт задачу из tasks[head], 
        //сдвигает head по кругу ((head + 1) % MAX_TASKS), уменьшает task_count - задач щас в очереди
        Task task = pool->tasks[pool->head];
        pool->head = (pool->head + 1) % MAX_TASKS;
        pool->task_count--;

        pthread_mutex_unlock(&pool->lock); //Отпускает замок lock (очень важно: сама отправка файла идёт без блокировки общего пула, иначе потоки работали бы по очереди!).

        task.function(task.arg);//Вызывает task.function(task.arg) — то есть send_file_to_client
    }
    return NULL;
}

ThreadPool* thread_pool_create(int num_threads) {
    ThreadPool *pool = calloc(1, sizeof(ThreadPool));//выделяет память под структуру пула через calloc
    if (!pool) return NULL;

    pool->thread_count = num_threads > MAX_THREADS ? MAX_THREADS : num_threads; //Если попросили больше макс запишется 8, Иначе запишется ровно столько, сколько попросили (num_threads).

    //нициализации мьютекс
    pthread_mutex_init(&pool->lock, NULL); //Создаёт и включает мьютекс-замок»
    pthread_cond_init(&pool->notify, NULL);

    for (int i = 0; i < pool->thread_count; i++) {
        pthread_create(&pool->threads[i], NULL, worker, pool);// создание потока
        /*1. &pool->threads[i] — адрес ячейки, куда система запишет уникальный номер (идентификатор) нового потока.
        2. NULL — стандартные настройки потока (размер стека и приоритет по умолчанию).
        3. worker — функция, которую новый поток начнёт выполнять сразу после рождения (как main для обычной программы).
        4. pool — указатель на общую структуру пула, который передастся внутрь worker(void *arg) в качестве аргумента arg, 
        чтобы все 8 потоков видели одну и ту же очередь задач, мьютекс и звоночек. */
    }
    return pool;
}

void thread_pool_add(ThreadPool *pool, void (*function)(void *), void *arg) {//вызывается главным потоком сервера
    pthread_mutex_lock(&pool->lock); // захватывает замок
    if (pool->task_count == MAX_TASKS) { //проверяет, не забита ли очередь до отказа (у вас MAX_TASKS = 128). Если попытаться положить 129-ю задачу, 
        //она перезапишет самую старую задачу, которую ещё не успел забрать воркер.
        pthread_mutex_unlock(&pool->lock);
        return;
    }
    // кладёт задачу в хвост очереди tasks[tail]
    pool->tasks[pool->tail].function = function;
    pool->tasks[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % MAX_TASKS;
    pool->task_count++;
    pthread_cond_signal(&pool->notify); // дёргает звоночек pthread_cond_signal(&pool->notify) (будит один спящий поток)
    pthread_mutex_unlock(&pool->lock); //отпускает замок
}

void thread_pool_destroy(ThreadPool *pool) {
    pthread_mutex_lock(&pool->lock);
    pool->shutdown = true; //ставит флаг, что надо удаляться в пуле потоков(г=нашей структуре)
    pthread_cond_broadcast(&pool->notify);//будит все потоки 
    pthread_mutex_unlock(&pool->lock);

    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL); // ждёт завершения каждого, так как цикл
    }
    //освобождает память
    pthread_mutex_destroy(&pool->lock);
    pthread_cond_destroy(&pool->notify);
    free(pool);
}