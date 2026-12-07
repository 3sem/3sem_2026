#define _POSIX_C_SOURCE 200809L
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>

#define SHM_NAME "/kostyshin_monte_carlo"

typedef struct {
    int threads;
    long long points;
    double seconds;
    long long hits[];
} Shared;

int main(void)
{
    int fd = shm_open(SHM_NAME, O_RDONLY, 0);
    if (fd == -1) {
        perror("shm_open (run program_a first)");
        return 1;
    }

    struct stat st;
    if (fstat(fd, &st) == -1 || st.st_size < (off_t)sizeof(Shared)) {
        perror("fstat");
        close(fd);
        return 1;
    }

    size_t size = (size_t)st.st_size;
    Shared *data = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (data == MAP_FAILED) {
        perror("mmap");
        return 1;
    }

    if (data->threads <= 0 || data->points <= 0 ||
        (size_t)data->threads > (size - sizeof(Shared)) / sizeof(long long)) {
        fprintf(stderr, "Invalid shared data\n");
        munmap(data, size);
        return 1;
    }

    long long hits = 0;
    for (int i = 0; i < data->threads; i++)
        hits += data->hits[i];

    double answer = (double)hits / (double)data->points;
    printf("Integral of x^2 from 0 to 1: %.8f\n", answer);
    printf("Exact value: %.8f\n", 1.0 / 3.0);
    printf("Threads: %d\nPoints: %lld\nTime: %.6f seconds\n",
           data->threads, data->points, data->seconds);

    munmap(data, size);
    shm_unlink(SHM_NAME);
    return 0;
}
