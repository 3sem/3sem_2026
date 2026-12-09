#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include "common.h"

/*
 * Задание 4, программа A. Интеграл 4/(1+x^2) на [0,1] методом Монте-Карло.
 *
 * У каждого потока своя ячейка счётчиков, поэтому синхронизация не нужна:
 * после pthread_join программа складывает ячейки и кладёт результат в
 * разделяемую память.
 */

typedef struct {
    shared_data *data;
    int index;
    unsigned long long points;
} worker;

static double now_seconds(void)
{
    struct timespec moment;
    clock_gettime(CLOCK_MONOTONIC, &moment);
    return (double)moment.tv_sec + (double)moment.tv_nsec / 1e9;
}

static double uniform(unsigned int *state)
{
    return rand_r(state) / (double)RAND_MAX;
}

static void *worker_main(void *argument)
{
    worker *task = argument;
    unsigned int state = 12345u + (unsigned int)task->index * 7919u;
    unsigned long long hits = 0;

    for (unsigned long long i = 0; i < task->points; ++i) {
        double x = uniform(&state);
        double y = 4.0 * uniform(&state);
        if (y <= 4.0 / (1.0 + x * x))
            ++hits;
    }

    task->data->cell_points[task->index] = task->points;
    task->data->cell_hits[task->index] = hits;
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "Usage: %s SHM THREADS POINTS\n", argv[0]);
        return 1;
    }

    const char *name = argv[1];
    int threads = atoi(argv[2]);
    unsigned long long points = strtoull(argv[3], NULL, 10);

    if (threads < 1 || threads > MAX_THREADS ||
        points < (unsigned long long)threads) {
        fprintf(stderr, "bad threads or points\n");
        return 1;
    }

    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd == -1) {
        perror("shm_open");
        return 1;
    }
    if (ftruncate(fd, sizeof(shared_data)) == -1) {
        perror("ftruncate");
        return 1;
    }

    shared_data *data = mmap(NULL, sizeof(shared_data),
                             PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (data == MAP_FAILED) {
        perror("mmap");
        return 1;
    }

    data->threads = threads;
    data->points = points;
    data->seconds = 0;

    pthread_t ids[MAX_THREADS];
    worker tasks[MAX_THREADS];
    unsigned long long base = points / (unsigned long long)threads;
    unsigned long long rest = points % (unsigned long long)threads;

    double started = now_seconds();
    for (int i = 0; i < threads; ++i) {
        tasks[i].data = data;
        tasks[i].index = i;
        tasks[i].points = base + (i < (int)rest ? 1 : 0);
        pthread_create(&ids[i], NULL, worker_main, &tasks[i]);
    }
    for (int i = 0; i < threads; ++i)
        pthread_join(ids[i], NULL);
    data->seconds = now_seconds() - started;

    printf("threads=%d\npoints=%llu\nseconds=%.6f\n",
           threads, points, data->seconds);

    munmap(data, sizeof(shared_data));
    return 0;
}
