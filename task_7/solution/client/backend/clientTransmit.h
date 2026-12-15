#ifndef CLIENT_TRANSMIT_H
#define CLIENT_TRANSMIT_H

#include "requestProtocol.h"

int sendCommand(int socketFd, ServerRequest request);
int receiveReply(int socketFd, ServerRequest request);

#endif /* CLIENT_TRANSMIT_H */
