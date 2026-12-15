#ifndef TASK_QUEUE_H
#define TASK_QUEUE_H

#include "task.h"
#include "common/ringBuffer.h"

typedef struct {
    RingBuffer_t buffer;
} TaskQueue_t;

int initTaskQueue(TaskQueue_t *queue, size_t capacity);
void destroyTaskQueue(TaskQueue_t *queue);
bool isTaskQueueEmpty(const TaskQueue_t *queue);
/* A full queue or a null function leaves the queue unchanged. */
bool pushTask(TaskQueue_t *queue, Task_t task);
bool popTask(TaskQueue_t *queue, Task_t *task);

#endif /* TASK_QUEUE_H */
