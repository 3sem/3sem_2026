#ifndef CONSTS_H
#define CONSTS_H

typedef enum errorCode_t {
    errSUCCESS = 0,
    errALLOC,
    errPIPE,
    errEPOLL,
    errPOLL,
    errREAD,
    errWRITE,
    errEVENT,
    errCLOSE,
} errorCode_t;

enum {
    WARMUP_ITERATIONS = 1000,
    RANDOM_SEED = 42,
    INIT_FD = -1,
};

#endif
