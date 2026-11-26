#ifndef CONSTS_H
#define CONSTS_H

#include <stddef.h>

typedef enum errorCode_t {
    errSUCCESS = 0,
    errEXIT_FAILURE = 1,
    errLONG_PATH = 2,
    errREADDIR = 3,
    errCLOSEDIR = 4,
    errOPEN,
    errREAD,
    errWRITE,
    errCLOSE,
    errLSTAT,
    errMKDIR,
    errREADLINK,
    errOPENDIR,
    errBUFFER_SIZE,
    errFORMAT,
    errFORK,
    errDUP2,
    errEXEC,
    errWAITPID,
    errDIFF,
    errPATCH,
    errSTAT,
    errUNLINK,
} errorCode_t;

static const size_t FILE_CP_BUFFER_SIZE = 8192;


#endif

