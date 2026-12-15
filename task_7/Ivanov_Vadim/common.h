#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>
#include <sys/types.h>

#define LINE_SIZE 512
#define BLOCK_SIZE 65536

int open_fifo(const char *path, int flags);
int write_all(int descriptor, const void *data, size_t size);
ssize_t read_data(int descriptor, void *data, size_t size);

#endif
