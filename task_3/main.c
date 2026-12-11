#define _POSIX_C_SOURCE 199309L

#include "ipc_bench.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main(int argc, char *argv[]) {
    if (argc != 5) {
        return 1;
    }
    
    const char *mode = argv[1];
    const char *file_in = argv[2];
    const char *file_out = argv[3];
    size_t buf_size = strtoull(argv[4], NULL, 10);

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    if (strcmp(mode, "fifo") == 0) {
        run_fifo(file_in, file_out, buf_size);
    } else if (strcmp(mode, "mq") == 0) {
        run_mq(file_in, file_out, buf_size);
    } else if (strcmp(mode, "shm") == 0) {
        run_shm(file_in, file_out, buf_size);
    }

    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) / 1e9;
    
    printf("%f\n", elapsed);

    return 0;
}