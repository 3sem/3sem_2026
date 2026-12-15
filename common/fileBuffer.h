#ifndef FILE_BUFFER_H
#define FILE_BUFFER_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct FileBuffer
{
    char* data;
    size_t size;
} FileBuffer;

int readFileBuffer(const char* fileName, FileBuffer* buffer);
int writeFileBuffer(const char* fileName, const FileBuffer* buffer);

bool validFileName(const char *name);
/* Read exactly size bytes. Publish the completed file without replacing an existing one. */
int saveFile(int sourceFd, uint64_t size, const char *directory, const char *name);

int reallocFileBuffer(FileBuffer* buffer, size_t newSize);
void freeFileBuffer(FileBuffer* buffer);

#endif /* FILE_BUFFER_H */
