#ifndef CONSTS_H
#define CONSTS_H

#include <sys/types.h>

typedef enum errorCode_t {
    errSUCCESS = 0,
    errEXIT_FAILURE,
    errLONG_PATH,
    errREADDIR,
    errCLOSEDIR,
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
    errRENAME,
    errTIME,
    errREALPATH,
    errBACKUP_LOCATION,
    errRMDIR,
    errALLOC,
} errorCode_t;

static const long DEFAULT_PERIOD_MS = 1000;

static const long MIN_PROCESS_PID = 1;

static const long MIN_PERIOD_MS = 1;

static const long MIN_HISTORY_COUNT = 1;

static const long MIN_HISTORY_OFFSET = 0;

static const long NS_PER_MILLISECOND = 1000000L;

static const mode_t PRIVATE_FILE_MODE = 0600;

static const int CHILD_DUP2_FAILED = 126;

static const int CHILD_EXEC_FAILED = 127;

#endif
