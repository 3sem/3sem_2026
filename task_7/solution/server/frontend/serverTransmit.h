#ifndef SERVER_TRANSMIT_H
#define SERVER_TRANSMIT_H

#include "requestProtocol.h"
#include "settings.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/select.h>

typedef struct {
    int fd;
    char buffer[MAX_COMMAND_LENGTH + 1];
    size_t used;
    bool busy;
} Connection_t;

typedef struct {
    int listenerFd;
    Connection_t connections[MAX_CLIENTS];
    fd_set readSet;
    int maxFd;
} ServerTransmit_t;

int initServerTransmit(ServerTransmit_t *transmit);
int destroyServerTransmit(ServerTransmit_t *transmit);
int processReadySockets(ServerTransmit_t *transmit, const fd_set *ready);

#endif /* SERVER_TRANSMIT_H */
