#ifndef SERVER_H
#define SERVER_H

#include <stddef.h>

#include "consts.h"

typedef struct {
    char line[MAX_COMMAND_LENGTH];
    size_t length;
} CommandBuffer;

typedef struct {
    int txFd;
    int rxFd;
} Client;

typedef struct {
    int registrationFd;
    Client clients[MAX_CLIENTS_COUNT];
    size_t clientCount;
} Server;

errorCode_t initServer(Server *server, const char *registrationPath);

errorCode_t waitRegistration(Server *server);

errorCode_t handleRegistrations(Server *server, CommandBuffer *input);

errorCode_t cleanServer(Server *server, const char *registrationPath);

errorCode_t registerClient(Server *server, char *command);

int runServer(const char *registrationPath);

#endif
