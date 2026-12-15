#include "clientHandler.h"

#include "common/fileBuffer.h"
#include "settings.h"

#include <stdio.h>

static int handleGetReply(const ReplyContext *context);

static const ReplyHandler replyHandlers[] = {
    [COM_GET] = handleGetReply,
};

ReplyHandler getReplyHandler(ServerCommand command)
{
    if ((size_t)command >= sizeof(replyHandlers) / sizeof(replyHandlers[0]))
        return NULL;
    return replyHandlers[command];
}

static int handleGetReply(const ReplyContext *context)
{
    const char *name = context->request.argument;
    if (saveFile(context->socketFd, context->reply.size, DOWNLOAD_DIRECTORY, name) == -1)
        return -1;
    printf("Saved %s/%s\n", DOWNLOAD_DIRECTORY, name);
    return 0;
}
