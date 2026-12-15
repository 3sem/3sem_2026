#ifndef SERVER_TRANSMIT_H
#define SERVER_TRANSMIT_H

#include "requestProtocol.h"
#include "settings.h"

#include <stddef.h>
#include <sys/select.h>
#include <sys/types.h>

typedef struct {
    char header[REPLY_HEADER_CAPACITY];
    size_t headerLength;
    size_t headerSent;
    int fileFd;
    off_t offset;
    uint64_t remaining;
} ResponseState_t;

typedef struct {
    int fd;
    char buffer[MAX_COMMAND_LENGTH + 1];
    size_t used;
    ResponseState_t response;
} Connection_t;

typedef struct {
    int listenerFd;
    Connection_t connections[MAX_CLIENTS];
    fd_set readSet;
    fd_set writeSet;
    int maxFd;
} ServerTransmit_t;

int initServerTransmit(ServerTransmit_t *transmit);
int destroyServerTransmit(ServerTransmit_t *transmit);
int processReadySockets(ServerTransmit_t *transmit, const fd_set *readable, const fd_set *writable);

#endif /* SERVER_TRANSMIT_H */
