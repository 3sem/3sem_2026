#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>
#include <sys/types.h>

#define REGISTER_FIFO "/tmp/fifo_server_register"
#define FILES_DIR "files"
#define BUFFER_SIZE 65536
#define LINE_SIZE 512
#define MAX_CLIENTS 64
#define WRITE_TIMEOUT_MS 5000

int WriteAll(int fd, const void* buf, size_t size);
ssize_t ReadLine(int fd, char* buf, size_t size, int timeout_ms);
int ReadExact(int fd, void* buf, size_t size, int timeout_ms);

#endif
