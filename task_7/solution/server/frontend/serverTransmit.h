#ifndef SERVER_TRANSMIT_H
#define SERVER_TRANSMIT_H

#include "requestProtocol.h"
#include "settings.h"
#include "serverResponse.h"

#include <stddef.h>

typedef struct {
    int fd;
    char buffer[MAX_COMMAND_LENGTH + 1];
    size_t used;
    ResponseState_t response;
} Connection_t;

typedef struct {
    int listenerFd;
    Connection_t connections[MAX_CLIENTS];
} ServerTransmit_t;

int initServerTransmit(ServerTransmit_t *transmit);
int destroyServerTransmit(ServerTransmit_t *transmit);
int acceptClient(ServerTransmit_t *transmit);
int disconnectClient(Connection_t *connection);
int readClient(Connection_t *connection);
ResponseStatus writeClient(Connection_t *connection);

typedef enum {
    COMMAND_INCOMPLETE,
    COMMAND_READY,
    COMMAND_MALFORMED
} CommandStatus;

/* Extract at most one complete line, leaving subsequent bytes in the buffer. */
CommandStatus takeCommand(Connection_t *connection, char line[static MAX_COMMAND_LENGTH + 1]);

#endif /* SERVER_TRANSMIT_H */
