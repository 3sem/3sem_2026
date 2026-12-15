#ifndef FUNC_COMMON_H
#define FUNC_COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>

char *read_file(const char *path, size_t *file_size)
{
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
        perror("open input");
        exit(1);
    }

    struct stat st;
    if (fstat(fd, &st) == -1 || st.st_size < 0 ||
        (uintmax_t)st.st_size > SIZE_MAX) {
        perror("fstat");
        close(fd);
        exit(1);
    }

    *file_size = (size_t)st.st_size;
    char *data = malloc(*file_size ? *file_size : 1);
    if (!data) {
        perror("malloc");
        close(fd);
        exit(1);
    }

    size_t offset = 0;
    while (offset < *file_size) {
        ssize_t n = read(fd, data + offset, *file_size - offset);
        if (n == -1 && errno == EINTR)
            continue;
        if (n <= 0) {
            perror("read input");
            free(data);
            close(fd);
            exit(1);
        }
        offset += (size_t)n;
    }

    close(fd);
    return data;
}

void write_all(int fd, const void *buffer, size_t size)
{
    const char *data = buffer;

    while (size > 0) {
        ssize_t n = write(fd, data, size);
        if (n == -1 && errno == EINTR)
            continue;
        if (n <= 0) {
            perror("write");
            exit(1);
        }
        data += n;
        size -= (size_t)n;
    }
}

void read_all(int fd, void *buffer, size_t size)
{
    char *data = buffer;

    while (size > 0) {
        ssize_t n = read(fd, data, size);
        if (n == -1 && errno == EINTR)
            continue;
        if (n <= 0) {
            fprintf(stderr, "Unexpected EOF while receiving data\n");
            exit(1);
        }
        data += n;
        size -= (size_t)n;
    }
}

void save_file(const char *path, const char *data, size_t size)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd == -1) {
        perror("open output");
        exit(1);
    }
    write_all(fd, data, size);
    close(fd);
}

size_t parse_buffer_size(const char *arg)
{
    char *end;
    errno = 0;
    unsigned long long value = strtoull(arg, &end, 10);

    if (errno || end == arg || *end != '\0' || arg[0] == '-' ||
        value == 0 || value > SIZE_MAX) {
        fprintf(stderr, "Invalid buffer size\n");
        exit(1);
    }
    return (size_t)value;
}

double elapsed_seconds(struct timespec start, struct timespec finish)
{
    return (finish.tv_sec - start.tv_sec) +
           (finish.tv_nsec - start.tv_nsec) / 1e9;
}
void check_args(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "Usage: %s input output buffer_size\n", argv[0]);
        exit(1);
    }
}

#endif
