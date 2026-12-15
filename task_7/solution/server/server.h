#ifndef SERVER_H
#define SERVER_H

#include "frontend/serverTransmit.h"
#include "tasks/requestTask.h"
#include "threadsPool.h"

typedef struct server_t {
    ServerTransmit_t transmit;
    ThreadsPool_t pool;
    RequestTask_t tasks[MAX_CLIENTS];
    int completionPipe[2];
} Server_t;

int initServer(Server_t *server);
int destroyServer(Server_t *server);
int runServer(void);

#endif
