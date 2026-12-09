#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <unistd.h>
#include <time.h>
#include "common.h"

typedef struct {
    int thread_id;
    long points_per_thread;
    shm_data_t *shm_ptr;
} thread_arg_t;

void* monte_carlo_worker(void* arg) {
    thread_arg_t *t_arg = (thread_arg_t*)arg;

    unsigned int seed = (unsigned int)(
        time(NULL) ^
        (getpid() << 16) ^
        ((unsigned int)t_arg->thread_id * 0x9E3779B9u)
    );

    long hits = 0;

    for (long i = 0; i < t_arg->points_per_thread; i++) {
        double x = (double)rand_r(&seed) / (double)RAND_MAX;
        double y = (double)rand_r(&seed) / (double)RAND_MAX;

        if (y <= x * x) {
            hits++;
        }
    }

    t_arg->shm_ptr->results[t_arg->thread_id] =
        (double)hits / (double)t_arg->points_per_thread;

    return NULL;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        printf("Usage: %s <total_points> <num_threads>\n", argv[0]);
        return 1;
    }

    long total_points = atol(argv[1]);
    int num_threads = atoi(argv[2]);

    if (num_threads < 1 || num_threads > MAX_THREADS || total_points < num_threads) {
        printf("Invalid arguments: need 1 <= threads <= %d and points >= threads\n",
               MAX_THREADS);
        return 1;
    }

    int shmid = shmget(SHM_KEY, sizeof(shm_data_t), 0666 | IPC_CREAT);
    if (shmid == -1) {
        perror("shmget");
        return 1;
    }

    shm_data_t *shm_ptr = (shm_data_t*)shmat(shmid, NULL, 0);
    if (shm_ptr == (void*)-1) {
        perror("shmat");
        return 1;
    }

    shm_ptr->num_threads = num_threads;
    shm_ptr->total_points = total_points;

    pthread_t threads[MAX_THREADS];
    thread_arg_t args[MAX_THREADS];

    long base = total_points / num_threads;
    int rem = (int)(total_points % num_threads);

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    int created = 0;

    for (int i = 0; i < num_threads; i++) {
        args[i].thread_id = i;
        args[i].points_per_thread = base + (i < rem ? 1 : 0);
        args[i].shm_ptr = shm_ptr;

        shm_ptr->thread_points[i] = args[i].points_per_thread;

        int rc = pthread_create(&threads[i], NULL, monte_carlo_worker, &args[i]);
        if (rc != 0) {
            fprintf(stderr, "pthread_create failed for thread %d: %d\n", i, rc);
            break;
        }

        created++;
    }

    for (int i = 0; i < created; i++) {
        pthread_join(threads[i], NULL);
    }

    if (created != num_threads) {
        shmdt(shm_ptr);
        return 1;
    }

    clock_gettime(CLOCK_MONOTONIC, &end);

    double elapsed = (end.tv_sec - start.tv_sec) +
                     (end.tv_nsec - start.tv_nsec) / 1e9;

    printf("[ProgA] Points: %ld, Threads: %d, Time: %.6f s\n",
           total_points, num_threads, elapsed);

    shmdt(shm_ptr);
    return 0;
}