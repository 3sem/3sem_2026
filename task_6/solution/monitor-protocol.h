#ifndef MONITOR_PROTOCOL_H
#define MONITOR_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MONITOR_COMMAND_STATUS = 1,
    MONITOR_COMMAND_SET_PERIOD = 2,
    MONITOR_COMMAND_DIFF = 3,
    MONITOR_COMMAND_SET_PID = 4,
    MONITOR_COMMAND_STOP = 5
} MonitorCommand;

typedef struct {
    uint8_t code;
    uint32_t argument;
} MonitorRequest;

typedef enum {
    MONITOR_REPLY_OK = 0,
    MONITOR_REPLY_UNKNOWN_COMMAND = 1,
    MONITOR_REPLY_INVALID_ARGUMENT = 2,
    MONITOR_REPLY_FAILED = 3
} MonitorReplyCode;

static inline bool monitorCommandHasArgument(MonitorCommand command)
{
    return command == MONITOR_COMMAND_SET_PERIOD || command == MONITOR_COMMAND_DIFF ||
           command == MONITOR_COMMAND_SET_PID;
}

enum { MONITOR_REPLY_CAPACITY = 256 };

#endif
