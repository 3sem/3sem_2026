#ifndef SERVER_FIFO_H
#define SERVER_FIFO_H

#include <stdbool.h>
#include <stddef.h>

int open_client_fifo(const char* path);
bool write_all(int fd,
               const char* data,
               size_t size);

#endif
