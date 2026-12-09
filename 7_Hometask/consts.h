#ifndef CONSTS_H
#define CONSTS_H

#include <sys/types.h>

enum {
    MAX_CLIENTS = 64,
    MAX_COMMAND_LENGTH = 256,
    TRANSFER_BUFFER_SIZE = 4096,
};

static const mode_t PRIVATE_FIFO_MODE = 0600;

#endif
