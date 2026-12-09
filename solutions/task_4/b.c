#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include "common.h"

/*
 * Задание 4, программа B. Читает результат программы A из разделяемой
 * памяти, складывает ячейки потоков и печатает интеграл.
 */

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s SHM\n", argv[0]);
        return 1;
    }

    int fd = shm_open(argv[1], O_RDONLY, 0);
    if (fd == -1) {
        perror("shm_open (сначала запустите программу a)");
        return 1;
    }

    shared_data *data = mmap(NULL, sizeof(shared_data), PROT_READ,
                             MAP_SHARED, fd, 0);
    close(fd);
    if (data == MAP_FAILED) {
        perror("mmap");
        return 1;
    }

    if (data->threads < 1 || data->points == 0) {
        fprintf(stderr, "результат ещё не готов\n");
        return 1;
    }

    unsigned long long points = 0;
    unsigned long long hits = 0;

    for (int i = 0; i < data->threads; ++i) {
        points += data->cell_points[i];
        hits += data->cell_hits[i];
    }

    const double pi = 3.141592653589793;
    double integral = 4.0 * (double)hits / (double)points;

    printf("threads=%d\n", data->threads);
    printf("points=%llu\n", points);
    printf("hits=%llu\n", hits);
    printf("integral=%.10f\n", integral);
    printf("exact=%.10f\n", pi);
    printf("seconds=%.6f\n", data->seconds);

    munmap(data, sizeof(shared_data));
    shm_unlink(argv[1]);
    return 0;
}
