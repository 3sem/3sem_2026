#ifndef SERVER_H
#define SERVER_H

#include <stddef.h>

#include "consts.h"

typedef struct {
    int txFd;
    int rxFd;
} Client;

typedef struct {
    int registrationFd;
    Client clients[MAX_CLIENTS];
    size_t clientCount;
} Server;

int runServer(const char *registrationPath);

#endif
