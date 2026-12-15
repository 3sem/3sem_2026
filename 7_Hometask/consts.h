#ifndef CONSTS_H
#define CONSTS_H

#include <sys/types.h>

typedef enum errorCode_t {
    errSUCCESS = 0,
    errREAD,
    errWRITE,
    errEOF,
    errMKFIFO,
    errOPEN,
    errCLOSE,
    errUNLINK,
    errSELECT,
    errCLIENTS_LIMIT,
    errCOMMAND,
    errSNPRINTF,
    errTHREAD,
    errSIGNAL,
    errQUEUE_FULL,
    errQUEUE_EMPTY,
    errPOOL_STOPPED,
} errorCode_t;

enum {
    MAX_CLIENTS_COUNT = 64,
    MAX_COMMAND_LENGTH = 256,
    FIFO_PATH_LENGTH = 64,
    TRANSFER_BUFFER_SIZE = 4096,
    POOL_QUEUE_SIZE = 64,
    POOL_THREAD_COUNT = 4,
};

static const mode_t PRIVATE_FIFO_MODE = 0600;

static const int INIT_FD = -1;

static const char COMMAND_DELIMITERS[] = " \t\r\n";

#endif
