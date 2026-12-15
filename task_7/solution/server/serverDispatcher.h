#ifndef SERVER_DISPATCHER_H
#define SERVER_DISPATCHER_H

#include "frontend/serverTransmit.h"

int serverLoop(ServerTransmit_t *transmit, int stopFd);

#endif
