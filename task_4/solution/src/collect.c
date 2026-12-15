/* Программа Б: читает результаты потоков из shm и считает интеграл. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"

static void die(const char *what)
{
    perror(what);
    exit(1);
}

int main(void)
{
    int fd;
    struct stat st;
    struct mc_shared *shm;
    long long total_hits = 0;
    double integral, exact;

    fd = shm_open(SHM_NAME, O_RDONLY, 0);
    if (fd < 0)
        die("shm_open (сначала запустите calc)");
    if (fstat(fd, &st) < 0)
        die("fstat");
    shm = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    if (shm == MAP_FAILED)
        die("mmap");
    close(fd);

    if (!shm->ready) {
        fprintf(stderr, "collect: calc ещё не закончил расчёт\n");
        return 1;
    }

    for (int i = 0; i < shm->nthreads; i++)
        total_hits += shm->hits[i];

    /* доля попавших под график точек * площадь прямоугольника */
    integral = (double)total_hits / shm->npoints * (X_TO - X_FROM) * Y_MAX;
    exact = -cos(X_TO) + cos(X_FROM);

    printf("threads=%d points=%lld time=%.6f integral=%.6f exact=%.6f error=%.2e\n",
           shm->nthreads, shm->npoints, shm->seconds, integral, exact,
           fabs(integral - exact));

    munmap(shm, st.st_size);
    shm_unlink(SHM_NAME);
    return 0;
}
