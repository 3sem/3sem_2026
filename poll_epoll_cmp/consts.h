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
    errALLOC,
} errorCode_t;

enum {
    MAX_PIPES = 50000,
    GROUP_PIPES = 10000,
    WARMUP_ITERATIONS = 100,
    ITERATIONS = 1000,
    REPEATS = 10,
    RANDOM_SEED = 42,
    INIT_FD = -1,
};

#endif
