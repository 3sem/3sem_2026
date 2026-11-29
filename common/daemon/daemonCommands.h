#ifndef DAEMON_COMMANDS_H
#define DAEMON_COMMANDS_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    DAEMON_COMMAND_STATUS = 1,
    DAEMON_COMMAND_SET_PERIOD = 2,
    DAEMON_COMMAND_DIFF = 3,
    DAEMON_COMMAND_SET_PID = 4,
    DAEMON_COMMAND_STOP = 5
} DaemonCommand;

typedef struct {
    const char *name;
    DaemonCommand code;
} DaemonCommandEntry;

typedef struct {
    uint8_t code;
    uint32_t argument;
} DaemonRequest;

typedef enum {
    DAEMON_REPLY_OK = 0,
    DAEMON_REPLY_UNKNOWN_COMMAND = 1,
    DAEMON_REPLY_INVALID_ARGUMENT = 2,
    DAEMON_REPLY_FAILED = 3
} DaemonReplyCode;

static inline bool daemonCommandHasArgument(DaemonCommand command)
{
    return command == DAEMON_COMMAND_SET_PERIOD || command == DAEMON_COMMAND_DIFF ||
           command == DAEMON_COMMAND_SET_PID;
}

enum { DAEMON_REPLY_CAPACITY = 256 };

#endif
