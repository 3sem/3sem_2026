#ifndef IPC_BENCH_H
#define IPC_BENCH_H

#include <stddef.h>

void run_fifo(const char *file_in, const char *file_out, size_t buf_size);
void run_mq(const char *file_in, const char *file_out, size_t buf_size);
void run_shm(const char *file_in, const char *file_out, size_t buf_size);

#endif