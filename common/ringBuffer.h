#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdbool.h>
#include <stddef.h>

/* Fixed-capacity FIFO. Elements are copied by value. No internal locking. */
typedef struct {
    unsigned char *data;
    size_t elementSize;
    size_t capacity;
    size_t head;
    size_t tail;
    size_t count;
} RingBuffer_t;

int initRingBuffer(RingBuffer_t *buffer, size_t capacity, size_t elementSize);
void destroyRingBuffer(RingBuffer_t *buffer);
bool pushRingBuffer(RingBuffer_t *buffer, const void *element);
bool popRingBuffer(RingBuffer_t *buffer, void *element);

#endif /* RING_BUFFER_H */
