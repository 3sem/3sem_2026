#ifndef CONSTS_H
#define CONSTS_H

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
} errorCode_t;

const size_t FILE_CP_BUFFER_SIZE = 8192;


#endif

