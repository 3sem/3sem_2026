#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include "requestProtocol.h"

typedef struct {
    ServerReply reply;
    int fileFd; /* Owned by the caller, or -1 if there is no file. */
} CommandResult_t;

CommandResult_t handleRequest(ServerRequest request);

#endif
