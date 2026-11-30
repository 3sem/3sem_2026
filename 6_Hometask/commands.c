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

const char COMMAND_HELP[] = "Commands: diff | history K [AGO] | period MS | pid PID | stop";

bool parseNumber(const char *text, long minimum, long *value) {
    assert(text);
    assert(value);

    const int decimalBase = 10;
    char *end;
    errno = 0;
    long number = strtol(text, &end, decimalBase);
    if (errno != 0 || end == text || *end != '\0' ||
        number < minimum || number > INT_MAX) {
        return false;
    }

    *value = number;
    return true;
}

static void printHistory(const Monitor *monitor, unsigned long count, unsigned long ago) {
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

static void handleCommand(Monitor *monitor, char *line) {
    assert(monitor);
    assert(line);

    const char *spaces = " \t\r";
    char *name = strtok(line, spaces);
    if (!name) {
        return;
    }

    char *arg = strtok(NULL, spaces);
    char *offset = strtok(NULL, spaces);
    long value;
    bool validValue = arg && parseNumber(arg, 1, &value);
    long ago = 0;

    if (!strcmp(name, "stop") && !arg) {
        monitor->running = false;
    } else if (!strcmp(name, "diff") && !arg) {
        printHistory(monitor, 1, 0);
    } else if (!strcmp(name, "history") && validValue &&
               (!offset || parseNumber(offset, 0, &ago)) && !strtok(NULL, spaces)) {
        printHistory(monitor, (unsigned long)value, (unsigned long)ago);
    } else if (!strcmp(name, "period") && !offset && validValue) {
        if (setSamplingPeriod(monitor->timerFd, value)) {
            printf("Period: %ld ms\n", value);
        }
    } else if (!strcmp(name, "pid") && !offset && validValue) {
        if (setMonitoredPid(monitor, value)) {
            printf("PID: %ld\n", value);
        }
    } else {
        puts(COMMAND_HELP);
    }

    fflush(stdout);
}

ssize_t readCommands(Monitor *monitor, int fd, CommandBuffer *input) {
    assert(monitor);
    assert(input);

    char buffer[COMMAND_LINE_SIZE];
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
