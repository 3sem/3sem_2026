#ifndef COMMANDS_H
#define COMMANDS_H

#include <sys/types.h>

#include "monitor.h"

#define COMMAND_LINE_SIZE 256

typedef struct {
    char line[COMMAND_LINE_SIZE];
    size_t length;
} CommandBuffer;

extern const char *const COMMAND_HELP;

bool parseNumber(const char *text, long minimum, long *value);

void printHistory(const Monitor *monitor, unsigned long count, unsigned long ago);

bool handleStopCommand(Monitor *monitor, const char *argument);

bool handleDiffCommand(const Monitor *monitor, const char *argument);

bool handleHistoryCommand(const Monitor *monitor, const char *countArgument,
                          const char *offsetArgument, const char *extraArgument);

bool handlePeriodCommand(Monitor *monitor, const char *argument, const char *extraArgument);

bool handlePidCommand(Monitor *monitor, const char *argument, const char *extraArgument);

bool handleRestoreCommand(const Monitor *monitor, const char *numberArgument,
                          const char *destination, const char *extraArgument);

void handleCommand(Monitor *monitor, char *line);

ssize_t readCommands(Monitor *monitor, int fd, CommandBuffer *input);

#endif
