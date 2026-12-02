#ifndef CONSTANTS_H
#define CONSTANTS_H

typedef enum ExitCode {
    EXIT_OK = 0,
    EXIT_INVALID_ARGUMENTS = 1,
    EXIT_INVALID_PID = 2,
    EXIT_SIGNAL_ERROR = 3,
    EXIT_PROTOCOL_ERROR = 4,
    EXIT_FILE_ERROR = 5
} ExitCode;

#endif
