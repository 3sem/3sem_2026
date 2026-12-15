/* Программа А: считает точки Монте-Карло в n потоках и кладёт результат в shm. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

struct worker_arg {
    int id;
    long long points;
    unsigned int seed;
    struct mc_shared *shm;
};

static void die(const char *what)
{
    perror(what);
    exit(1);
}

static long long parse_num(const char *s, const char *name)
{
    char *end;
    long long v;

    errno = 0;
    v = strtoll(s, &end, 10);
    if (errno != 0 || *end != '\0' || v <= 0) {
        fprintf(stderr, "calc: плохое значение %s: %s\n", name, s);
        exit(2);
    }
    return v;
}

static double now_sec(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void *worker(void *p)
{
    struct worker_arg *arg = p;
    /* rand() держит общий для всех потоков lock, поэтому rand_r со своим seed */
    unsigned int seed = arg->seed;
    long long hits = 0;

    for (long long i = 0; i < arg->points; i++) {
        double x = X_FROM + (X_TO - X_FROM) * rand_r(&seed) / RAND_MAX;
        double y = Y_MAX * rand_r(&seed) / RAND_MAX;

        if (y <= f(x))
            hits++;
    }

    /* Считаем в локальной переменной и пишем в shm один раз в конце. */
    arg->shm->hits[arg->id] = hits;
    return NULL;
}

int main(int argc, char **argv)
{
    int nthreads;
    long long npoints;
    size_t shm_size;
    int fd;
    struct mc_shared *shm;
    pthread_t *tids;
    struct worker_arg *args;
    unsigned int base_seed;
    double t0, t1;

    if (argc != 3) {
        fprintf(stderr, "использование: calc <число_потоков> <число_точек>\n");
        return 2;
    }
    nthreads = (int)parse_num(argv[1], "потоков");
    npoints = parse_num(argv[2], "точек");

    shm_size = sizeof(struct mc_shared) + nthreads * sizeof(long long);
    fd = shm_open(SHM_NAME, O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd < 0)
        die("shm_open");
    if (ftruncate(fd, shm_size) < 0)
        die("ftruncate");
    shm = mmap(NULL, shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (shm == MAP_FAILED)
        die("mmap");
    close(fd);

    shm->ready = 0;
    shm->nthreads = nthreads;
    shm->npoints = npoints;

    tids = malloc(nthreads * sizeof(*tids));
    args = malloc(nthreads * sizeof(*args));
    if (tids == NULL || args == NULL)
        die("malloc");

    base_seed = (unsigned int)time(NULL) ^ (unsigned int)getpid();

    t0 = now_sec();
    for (int i = 0; i < nthreads; i++) {
        args[i].id = i;
        /* N/n точек на поток, остаток раздаём первым потокам */
        args[i].points = npoints / nthreads + (i < npoints % nthreads ? 1 : 0);
        args[i].seed = base_seed + 7919u * i;
        args[i].shm = shm;

        int err = pthread_create(&tids[i], NULL, worker, &args[i]);
        if (err != 0) {
            fprintf(stderr, "calc: pthread_create: %s\n", strerror(err));
            exit(1);
        }
    }
    for (int i = 0; i < nthreads; i++)
        pthread_join(tids[i], NULL);
    t1 = now_sec();

    shm->seconds = t1 - t0;
    shm->ready = 1;

    printf("calc: %d потоков, %lld точек, %.4f с\n", nthreads, npoints, t1 - t0);

    free(tids);
    free(args);
    munmap(shm, shm_size);
    return 0;
}
