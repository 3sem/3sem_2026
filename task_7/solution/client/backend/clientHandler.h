#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

#include "requestProtocol.h"

typedef struct {
    ServerRequest request;
    ServerReply reply;
    int socketFd;
} ReplyContext;

/* Borrowed for this call. Consume reply.size bytes before returning success. */
typedef int (*ReplyHandler)(const ReplyContext *context);

ReplyHandler getReplyHandler(ServerCommand command);

#endif /* CLIENT_HANDLER_H */
