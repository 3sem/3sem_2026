#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "commands.h"
#include "backup.h"
#include "consts.h"

const char *const COMMAND_HELP =
    "Commands: diff | history K [AGO] | period MS | pid PID | restore NUMBER DIR | stop";

bool parseNumber(const char *text, long minimum, long *value) {
    assert(text);
    assert(value);

    const int decimalBase = 10;
    char *end = NULL;
    errno = 0;
    long number = strtol(text, &end, decimalBase);
    if (errno != 0 || end == text || *end != '\0' ||
        number < minimum || number > INT_MAX) {
        return false;
    }

    *value = number;
    return true;
}

void printHistory(const Monitor *monitor, unsigned long count, unsigned long ago) {
    assert(monitor);

    if (ago >= monitor->sampleNumber) {
        puts("No samples in that range");
        return;
    }

    unsigned long number = monitor->sampleNumber - ago;
    while (count > 0 && number > 0) {
        if (printSample(monitor->backupPath, number) != errSUCCESS) {
            fprintf(stderr, "Cannot print sample %lu\n", number);
            return;
        }
        --count;
        --number;
    }
}

bool handleStopCommand(Monitor *monitor, const char *argument) {
    assert(monitor);

    if (argument) {
        return false;
    }
    monitor->running = false;
    return true;
}

bool handleDiffCommand(const Monitor *monitor, const char *argument) {
    assert(monitor);

    if (argument) {
        return false;
    }
    printHistory(monitor, MIN_HISTORY_COUNT, MIN_HISTORY_OFFSET);
    return true;
}

bool handleHistoryCommand(const Monitor *monitor, const char *countArgument,
                          const char *offsetArgument, const char *extraArgument) {
    assert(monitor);

    long sampleCount = 0;
    long samplesAgo = 0;
    if (!countArgument || !parseNumber(countArgument, MIN_HISTORY_COUNT, &sampleCount) ||
        (offsetArgument && !parseNumber(offsetArgument, MIN_HISTORY_OFFSET, &samplesAgo)) ||
        extraArgument) {
        return false;
    }
    printHistory(monitor, (unsigned long)sampleCount, (unsigned long)samplesAgo);
    return true;
}

bool handlePeriodCommand(Monitor *monitor, const char *argument, const char *extraArgument) {
    assert(monitor);

    long periodMs = 0;
    if (!argument || extraArgument || !parseNumber(argument, MIN_PERIOD_MS, &periodMs)) {
        return false;
    }
    if (setSamplingPeriod(monitor->timerFd, periodMs)) {
        printf("Period: %ld ms\n", periodMs);
    }
    return true;
}

bool handlePidCommand(Monitor *monitor, const char *argument, const char *extraArgument) {
    assert(monitor);

    long processPid = 0;
    if (!argument || extraArgument || !parseNumber(argument, MIN_PROCESS_PID, &processPid)) {
        return false;
    }
    if (setMonitoredPid(monitor, processPid)) {
        printf("PID: %ld\n", processPid);
    }
    return true;
}

bool handleRestoreCommand(const Monitor *monitor, const char *numberArgument,
                          const char *destination, const char *extraArgument) {
    assert(monitor);

    long number = 0;
    if (!numberArgument || !destination || extraArgument ||
        !parseNumber(numberArgument, MIN_SAMPLE_NUMBER, &number)) {
        return false;
    }
    if ((unsigned long)number > monitor->sampleNumber) {
        fprintf(stderr, "Sample %ld does not exist\n", number);
    } else if (restoreBackup(monitor->backupPath, (unsigned long)number,
                             destination) == errSUCCESS) {
        printf("Restored sample %ld to %s\n", number, destination);
    }
    return true;
}

void handleCommand(Monitor *monitor, char *line) {
    assert(monitor);
    assert(line);

    const char *delimiters = " \t\r";
    char *commandName = strtok(line, delimiters);
    if (!commandName) {
        return;
    }

    char *firstArgument = strtok(NULL, delimiters);
    char *secondArgument = strtok(NULL, delimiters);
    char *extraArgument = strtok(NULL, delimiters);
    bool validCommand = false;

    if (strcmp(commandName, "stop") == 0) {
        validCommand = handleStopCommand(monitor, firstArgument);
    } else if (strcmp(commandName, "diff") == 0) {
        validCommand = handleDiffCommand(monitor, firstArgument);
    } else if (strcmp(commandName, "history") == 0) {
        validCommand = handleHistoryCommand(monitor, firstArgument, secondArgument, extraArgument);
    } else if (strcmp(commandName, "period") == 0) {
        validCommand = handlePeriodCommand(monitor, firstArgument, secondArgument);
    } else if (strcmp(commandName, "pid") == 0) {
        validCommand = handlePidCommand(monitor, firstArgument, secondArgument);
    } else if (strcmp(commandName, "restore") == 0) {
        validCommand = handleRestoreCommand(monitor, firstArgument, secondArgument, extraArgument);
    }

    if (!validCommand) {
        puts(COMMAND_HELP);
    }
    fflush(stdout);
}

ssize_t readCommands(Monitor *monitor, int fd, CommandBuffer *input) {
    assert(monitor);
    assert(input);

    char buffer[COMMAND_LINE_SIZE] = {0};
    ssize_t size = read(fd, buffer, sizeof(buffer));

    for (ssize_t i = 0; i < size && monitor->running; ++i) {
        if (buffer[i] == '\n') {
            if (input->length < sizeof(input->line)) {
                input->line[input->length] = '\0';
                handleCommand(monitor, input->line);
            } else {
                fprintf(stderr, "Command is too long\n");
            }
            input->length = 0;
        } else if (input->length < sizeof(input->line)) {
            input->line[input->length++] = buffer[i];
        }
    }
    return size;
}
