#ifndef SERVER_RESPONSE_H
#define SERVER_RESPONSE_H

#include "requestProtocol.h"

/* Both descriptors remain with the caller. */
int sendResponse(int socketFd, ServerReply reply, int fileFd);

#endif
