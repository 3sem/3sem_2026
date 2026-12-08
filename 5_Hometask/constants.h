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
    errSLEEP,
    errREAD_PID_MAX
} errorCode_t;

static const int EOF_ACK = 0;

static const int PROGRAM_NAME_ARG = 0;
static const int RECEIVER_PID_ARG = 1;
static const int INPUT_FILE_ARG = 2;
static const int OUTPUT_FILE_ARG = 1;
static const int SENDER_ARG_COUNT = 3;
static const int RECEIVER_ARG_COUNT = 2;

static const int PID_DECIMAL_BASE = 10;
static const int MIN_PID = 2;
static const int UNSET_PID = 0;

static const int SIGNAL_WORD_BYTES = sizeof(int);
static const int EOF_BLOCK_SIZE = 0;
static const int OUTPUT_FILE_MODE = 0666;

static const int MILLISECONDS_PER_SECOND = 1000;
static const int NANOSECONDS_PER_MILLISECOND = 1000000;
static const int SIGNAL_TIMEOUT_MS = 50000;
static const int SIGNAL_RETRY_NS = 1000000;

#endif
