#ifndef SERVER_TASK_H
#define SERVER_TASK_H

typedef void (*TaskFunction)(void *arg);

typedef struct {
    TaskFunction function;
    void *arg; /* Borrowed until the function returns. */
} Task_t;

#endif /* SERVER_TASK_H */
