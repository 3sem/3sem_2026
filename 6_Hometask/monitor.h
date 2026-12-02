#ifndef MONITOR_H
#define MONITOR_H

#include <limits.h>
#include <stdbool.h>

#include "backup.h"

typedef struct {
    long pid;
    bool running;
    char backupPath[PATH_MAX];

    unsigned long sampleNumber;

    int timerFd;
    int commandFd;
    int signalFd;

    FileState *files;
} Monitor;

bool getSourceDirectory(const Monitor *monitor, long pid, char *path);

bool setMonitoredPid(Monitor *monitor, long pid);

bool setSamplingPeriod(int timerFd, long milliseconds);

bool takeSample(Monitor *monitor);

int monitorLoop(Monitor *monitor, bool isDaemonMode);

int createSignalFd(void);

int createCommandFd(const char *fifoPath);

int startMonitor(Monitor *monitor, bool isDaemonMode);

bool detachDaemon(const char *backupPath);

int runMonitor(long pid, const char *backupPath, bool isDaemonMode);

#endif
