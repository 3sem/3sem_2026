#define _POSIX_C_SOURCE 200809L

#include "serverExecutor.h"

#include "backend/serverHandler.h"
#include "frontend/serverResponse.h"
#include "tasks/requestTask.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

static int executeRequest(RequestTask_t *task);

void executeRequestTask(void *arg)
{
    RequestTask_t *task = arg;
    int completionFd = task->completionFd;
    TaskResult_t result = { .connectionIndex = task->connectionIndex };
    result.status = executeRequest(task) == 0 ? TASK_SUCCESS : TASK_CONNECTION_ERROR;

    /* Do not access task after publishing the result. */
    ssize_t written;
    do {
        written = write(completionFd, &result, sizeof(result));
    } while (written == -1 && errno == EINTR);
    if (written != sizeof(result)) {
        /* Without completion notifications the dispatcher cannot recover ownership. */
        fprintf(stderr, "Failed to notify dispatcher\n");
        kill(getpid(), SIGTERM);
    }
}

static int executeRequest(RequestTask_t *task)
{
    ServerRequest request;
    ServerReplyCode status = parseRequest(task->command, &request);
    if (status != REPLY_OK)
        return sendResponse(task->socketFd, (ServerReply){ .code = status }, -1);

    CommandResult_t result = handleRequest(request);
    int sent = sendResponse(task->socketFd, result.reply, result.fileFd);
    if (result.fileFd >= 0)
        close(result.fileFd);
    return sent;
}
