#include "monte_carlo.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int parseUnsigned(const char *text, uint64_t *value)
{
    if (*text == '\0') {
        return -1;
    }
    for (const char *digit = text; *digit != '\0'; ++digit) {
        if (*digit < '0' || *digit > '9') {
            return -1;
        }
    }
    errno = 0;
    unsigned long long parsed = strtoull(text, NULL, 10);
    if (errno != 0 || parsed > UINT64_MAX) {
        return -1;
    }
    *value = (uint64_t)parsed;
    return 0;
}

int validParameters(uint64_t points, uint64_t threads)
{
    return points > 0 && points <= UINT64_MAX / 2 && threads > 0 &&
           threads <= MAX_THREADS && threads <= points;
}

size_t sharedSize(uint64_t threads)
{
    return sizeof(SharedData) + (size_t)threads * sizeof(Result);
}

uint64_t chunkSize(uint64_t points, uint64_t threads, uint64_t index)
{
    return points / threads + (index < points % threads);
}

double monotonicTime(void)
{
    struct timespec timestamp;
    if (clock_gettime(CLOCK_MONOTONIC, &timestamp) == -1) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (double)timestamp.tv_sec + (double)timestamp.tv_nsec * 1e-9;
}

SharedData *mapShared(int shared_fd, size_t *mapped_size)
{
    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) {
        fprintf(stderr, "Cannot determine page size\n");
        return NULL;
    }
    struct stat info;
    if (fstat(shared_fd, &info) == -1) {
        perror("fstat shared memory");
        return NULL;
    }
    if (info.st_size < (off_t)sizeof(SharedData) ||
        info.st_size > (off_t)(sharedSize(MAX_THREADS) + (size_t)page_size - 1)) {
        fprintf(stderr, "Invalid shared memory size\n");
        return NULL;
    }
    *mapped_size = (size_t)info.st_size;
    SharedData *shared = mmap(NULL, *mapped_size, PROT_READ | PROT_WRITE,
                              MAP_SHARED, shared_fd, 0);
    if (shared == MAP_FAILED) {
        perror("mmap");
        return NULL;
    }
    if (shared->magic != SHARED_MAGIC ||
        (shared->block_size != 0 && shared->block_size != BLOCK_POINTS) ||
        !validParameters(shared->points, shared->threads) ||
        /* Darwin reports the page-rounded size for POSIX shared memory. */
        *mapped_size < sharedSize(shared->threads) ||
        *mapped_size - sharedSize(shared->threads) >= (size_t)page_size) {
        fprintf(stderr, "Invalid shared memory header: size=%zu, magic=%llx, N=%llu, n=%llu\n",
                *mapped_size, (unsigned long long)shared->magic,
                (unsigned long long)shared->points, (unsigned long long)shared->threads);
        munmap(shared, *mapped_size);
        return NULL;
    }
    return shared;
}
