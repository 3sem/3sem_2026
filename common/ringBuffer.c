#include "ringBuffer.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int initRingBuffer(RingBuffer_t *buffer, size_t capacity, size_t elementSize)
{
    *buffer = (RingBuffer_t){0};
    if (capacity == 0 || elementSize == 0) {
        errno = EINVAL;
        return -1;
    }
    if (capacity > SIZE_MAX / elementSize) {
        errno = EOVERFLOW;
        return -1;
    }

    buffer->data = malloc(capacity * elementSize);
    if (!buffer->data)
        return -1;

    buffer->capacity = capacity;
    buffer->elementSize = elementSize;
    return 0;
}

void destroyRingBuffer(RingBuffer_t *buffer)
{
    free(buffer->data);
    *buffer = (RingBuffer_t){0};
}

bool pushRingBuffer(RingBuffer_t *buffer, const void *element)
{
    if (buffer->count == buffer->capacity)
        return false;

    memcpy(buffer->data + buffer->tail * buffer->elementSize, element, buffer->elementSize);
    buffer->tail = (buffer->tail + 1) % buffer->capacity;
    ++buffer->count;
    return true;
}

bool popRingBuffer(RingBuffer_t *buffer, void *element)
{
    if (buffer->count == 0)
        return false;

    memcpy(element, buffer->data + buffer->head * buffer->elementSize, buffer->elementSize);
    buffer->head = (buffer->head + 1) % buffer->capacity;
    --buffer->count;
    return true;
}
