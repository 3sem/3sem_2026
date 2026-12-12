#ifndef SERVER_H
#define SERVER_H

#include "frontend/serverTransmit.h"
#include "threadsPool.h"

typedef struct server_t {
    ServerTransmit_t transmit;
    ThreadsPool_t pool;
} Server_t;

int initServer(Server_t *server);
int destroyServer(Server_t *server);
int runServer(void);

#endif /* SERVER_H */
