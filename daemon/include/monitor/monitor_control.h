#ifndef MONITOR_CONTROL_H
#define MONITOR_CONTROL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

enum monitor_command_kind {
    MONITOR_COMMAND_PERIOD,
    MONITOR_COMMAND_PID,
    MONITOR_COMMAND_DIFF,
};

struct monitor_command {
    enum monitor_command_kind kind;
    long value;
};

struct monitor_control {
    int directory_fd;
    int fifo_fd;
    char line[128];
    size_t length;
    bool discard_line;
};

bool open_monitor_control(struct monitor_control* control,
                          const char* history_directory);
bool close_monitor_control(struct monitor_control* control);
bool read_monitor_control(struct monitor_control* control,
                          bool (*handle)(const struct monitor_command* command,
                                         FILE* reply,
                                         void* context),
                          void* context);
bool send_monitor_command(const char* history_directory,
                          int argument_count,
                          char* const arguments[]);

#endif
