#ifndef REQUEST_TASK_H
#define REQUEST_TASK_H

#include "requestProtocol.h"

#include <stddef.h>

typedef struct {
    size_t connectionIndex;
    int socketFd;
    int completionFd;
    char command[MAX_COMMAND_LENGTH + 1];
} RequestTask_t;

/* A delivered ERR reply also counts as a successful exchange. */
typedef enum {
    TASK_SUCCESS,
    TASK_CONNECTION_ERROR
} TaskStatus;

typedef struct {
    size_t connectionIndex;
    TaskStatus status;
} TaskResult_t;

#endif /* REQUEST_TASK_H */
