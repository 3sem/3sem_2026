#ifndef COMMANDS_H
#define COMMANDS_H

#include <sys/types.h>

#include "monitor.h"

enum { COMMAND_LINE_SIZE = 256 };

typedef struct {
    char line[COMMAND_LINE_SIZE];
    size_t length;
} CommandBuffer;

extern const char COMMAND_HELP[];

bool parseNumber(const char *text, long minimum, long *value);

void printHistory(const Monitor *monitor, unsigned long count, unsigned long ago);

void handleCommand(Monitor *monitor, char *line);

ssize_t readCommands(Monitor *monitor, int fd, CommandBuffer *input);

#endif
