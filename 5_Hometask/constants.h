#ifndef CONSTANTS_H
#define CONSTANTS_H

typedef enum errorCode {
    errSUCCESS = 0,
    errINVALID_ARG,
    errINVALID_PID,
    errSIGNAL_SET_INIT,
    errSIGNAL_SET_ADD,
    errSIGNAL_BLOCK,
    errSIGNAL_WAIT,
    errSEND_SIZE,
    errSEND_DATA,
    errSEND_ACK,
    errINVALID_SENDER,
    errINVALID_ACK,
    errINVALID_BLOCK_SIZE,
    errOPEN_INPUT,
    errREAD_INPUT,
    errCLOSE_INPUT,
    errOPEN_OUTPUT,
    errWRITE_OUTPUT,
    errCLOSE_OUTPUT,
    errCLOCK,
    errTIMEOUT,
    errSIGNAL_SEND,
    errSLEEP
} errorCode_t;

static const int EOF_ACK = 0;

enum {
    SIGNAL_TIMEOUT_MS = 5000,
    SIGNAL_RETRY_NS = 1000000
};

#endif
