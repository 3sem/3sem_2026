#ifndef CONSTS_H
#define CONSTS_H

typedef enum errorCode_t {
    errSUCCESS = 0,
    errPIPE,
    errEPOLL,
    errPOLL,
    errREAD,
    errWRITE,
    errEVENT,
    errCLOSE,
} errorCode_t;

enum {
    MAX_PIPES = 10000,
    ITERATIONS = 20000,
    REPEATS = 5,
    WARMUP_ITERATIONS = 1000,
    RANDOM_SEED = 42,
    INIT_FD = -1,
};

#endif
