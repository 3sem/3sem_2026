#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

#define SHM_NAME "/kostyshin_monte_carlo"

typedef struct {
    int threads;
    long long points;
    double seconds;
    long long hits[];
} Shared;

typedef struct {
    Shared *data;
    int number;
    unsigned int seed;
} ThreadInfo;

static double random_number(unsigned int *seed)
{
    return (double)rand_r(seed) / RAND_MAX;
}

static void *calculate(void *arg)
{
    ThreadInfo *info = arg;
    long long count = 0;
    long long n = info->data->points / info->data->threads;
    if (info->number < info->data->points % info->data->threads)
        n++;

    for (long long i = 0; i < n; i++) {
        double x = random_number(&info->seed);
        double y = random_number(&info->seed);
        if (y <= x * x)
            count++;
    }

    info->data->hits[info->number] = count;
    return NULL;
}

static double elapsed(struct timespec a, struct timespec b)
{
    return (double)(b.tv_sec - a.tv_sec) +
           (double)(b.tv_nsec - a.tv_nsec) / 1000000000.0;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s threads points\n", argv[0]);
        return 1;
    }

    int threads = atoi(argv[1]);
    long long points = atoll(argv[2]);
    if (threads <= 0 || points <= 0 || threads > 10000 ||
        (size_t)threads > (SIZE_MAX - sizeof(Shared)) / sizeof(long long)) {
        fprintf(stderr, "Invalid threads or points\n");
        return 1;
    }

    size_t size = sizeof(Shared) + (size_t)threads * sizeof(long long);
    int fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0600);
    if (fd == -1) {
        perror("shm_open");
        return 1;
    }
    if (ftruncate(fd, (off_t)size) == -1) {
        perror("ftruncate");
        close(fd);
        shm_unlink(SHM_NAME);
        return 1;
    }

    Shared *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (data == MAP_FAILED) {
        perror("mmap");
        shm_unlink(SHM_NAME);
        return 1;
    }

    data->threads = threads;
    data->points = points;
    data->seconds = 0;
    for (int i = 0; i < threads; i++)
        data->hits[i] = 0;

    pthread_t *ids = calloc((size_t)threads, sizeof(pthread_t));
    ThreadInfo *info = calloc((size_t)threads, sizeof(ThreadInfo));
    if (ids == NULL || info == NULL) {
        perror("calloc");
        free(ids);
        free(info);
        munmap(data, size);
        shm_unlink(SHM_NAME);
        return 1;
    }

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    int started = 0;
    for (int i = 0; i < threads; i++) {
        info[i].data = data;
        info[i].number = i;
        info[i].seed = (unsigned int)time(NULL) ^ (unsigned int)(i * 1234567U);
        if (pthread_create(&ids[i], NULL, calculate, &info[i]) != 0) {
            fprintf(stderr, "pthread_create failed\n");
            break;
        }
        started++;
    }
    for (int i = 0; i < started; i++)
        pthread_join(ids[i], NULL);
    clock_gettime(CLOCK_MONOTONIC, &end);

    if (started == threads) {
        data->seconds = elapsed(start, end);
        printf("Threads: %d\nTime: %.6f seconds\n", threads, data->seconds);
    } else {
        fprintf(stderr, "Not all threads started\n");
    }

    free(ids);
    free(info);
    munmap(data, size);
    return started == threads ? 0 : 1;
}
