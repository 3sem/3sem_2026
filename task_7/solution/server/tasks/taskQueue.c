#include "taskQueue.h"

int initTaskQueue(TaskQueue_t *queue, size_t capacity)
{
    return initRingBuffer(&queue->buffer, capacity, sizeof(Task_t));
}

void destroyTaskQueue(TaskQueue_t *queue)
{
    destroyRingBuffer(&queue->buffer);
}

bool isTaskQueueEmpty(const TaskQueue_t *queue)
{
    return queue->buffer.count == 0;
}

bool pushTask(TaskQueue_t *queue, Task_t task)
{
    return task.function && pushRingBuffer(&queue->buffer, &task);
}

bool popTask(TaskQueue_t *queue, Task_t *task)
{
    return popRingBuffer(&queue->buffer, task);
}
