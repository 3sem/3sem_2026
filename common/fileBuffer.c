#define _POSIX_C_SOURCE 200809L

#include "fileBuffer.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int readFileBuffer(const char* fileName, FileBuffer* buffer)
{
    assert( fileName);
    assert( buffer);
    assert( !buffer->data && buffer->size == 0);

    FILE* file = fopen( fileName, "rb");
    assert(file);

    struct stat fileInfo = {0};
    if(fstat(fileno(file), &fileInfo) != 0){
        perror("file size");
        fclose(file);
        return -1;
    }

    buffer->size = (size_t) fileInfo.st_size;

    buffer->data = (char*) malloc(buffer->size ? buffer->size : 1);
    assert(buffer->data);

    if( fread( buffer->data, 1, buffer->size, file) != buffer->size )
    {
        printf("File not read!\n");
        freeFileBuffer(buffer);
        fclose(file);
        return -1;
    }

    fclose(file);
    return 0;
}

static int writeBuffer(int fd, const FileBuffer *buffer)
{
    size_t written = 0;
    while (written < buffer->size) {
        ssize_t count = write(fd, buffer->data + written, buffer->size - written);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0) {
            if (count == 0)
                errno = EIO;
            perror("file write");
            return -1;
        }
        written += (size_t)count;
    }
    return 0;
}

static int closeOutput(int fd)
{
    if (close(fd) == -1) {
        perror("file close");
        return -1;
    }
    return 0;
}

int writeFileBuffer(const char* fileName, const FileBuffer* buffer)
{
    assert( fileName);
    assert( buffer);
    assert( buffer->data || buffer->size == 0);

    int fd = open(fileName, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd == -1) {
        perror("file open");
        return -1;
    }

    int result = writeBuffer(fd, buffer);
    if (closeOutput(fd) == -1)
        return -1;
    return result;
}

static int copyBytes(int sourceFd, int outputFd, uint64_t remaining)
{
    char data[64 * 1024];
    FileBuffer chunk = { .data = data };
    while (remaining > 0) {
        size_t size = remaining < sizeof(data) ? (size_t)remaining : sizeof(data);
        ssize_t count = read(sourceFd, data, size);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0) {
            if (count == -1)
                perror("file read");
            else
                fprintf(stderr, "Unexpected end of input\n");
            return -1;
        }
        chunk.size = (size_t)count;
        if (writeBuffer(outputFd, &chunk) == -1)
            return -1;
        remaining -= chunk.size;
    }
    return 0;
}

bool validFileName(const char *name)
{
    return name && *name && !strchr(name, '/') &&
           strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

int saveFile(int sourceFd, uint64_t size, const char *directory, const char *name)
{
    if (!validFileName(name)) {
        fprintf(stderr, "Invalid file name\n");
        return -1;
    }

    char path[PATH_MAX];
    char temporary[PATH_MAX];
    int length = snprintf(path, sizeof(path), "%s/%s", directory, name);
    int tempLength = snprintf(temporary, sizeof(temporary), "%s/.partial-XXXXXX", directory);
    if (length < 0 || (size_t)length >= sizeof(path) ||
        tempLength < 0 || (size_t)tempLength >= sizeof(temporary)) {
        fprintf(stderr, "Invalid output path\n");
        return -1;
    }
    if (mkdir(directory, 0700) == -1 && errno != EEXIST) {
        perror(directory);
        return -1;
    }

    int fd = mkstemp(temporary);
    if (fd == -1) {
        perror("mkstemp");
        return -1;
    }

    int result = copyBytes(sourceFd, fd, size);
    if (closeOutput(fd) == -1)
        result = -1;
    if (result == 0 && link(temporary, path) == -1) {
        perror(path);
        result = -1;
    }
    if (unlink(temporary) == -1) {
        perror(temporary);
        result = -1;
    }
    return result;
}

int reallocFileBuffer(FileBuffer* buffer, size_t newSize)
{
    assert(buffer);
    assert(buffer->data || buffer->size == 0);

    if (newSize == 0) {
        freeFileBuffer(buffer);
        return 0;
    }

    // printf("newSize = %lu\n", newSize);
    char* newData = realloc(buffer->data, newSize);
    if (!newData) {
        perror("buffer realloc");
        return -1;
    }

    buffer->data = newData;
    buffer->size = newSize;
    return 0;
}

void freeFileBuffer(FileBuffer* buffer)
{
    assert(buffer);

    free(buffer->data);
    buffer->data = NULL;
    buffer->size = 0;
}
