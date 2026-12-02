#ifndef MONITOR_H
#define MONITOR_H

#include <limits.h>
#include <stdbool.h>

#include "backup.h"

typedef struct {
    char backupPath[PATH_MAX];
    long pid;
    unsigned long sampleNumber;
    int timerFd;
    bool running;
    FileState *files;
} Monitor;

bool getSourceDirectory(const Monitor *monitor, long pid, char *path);

bool setMonitoredPid(Monitor *monitor, long pid);

bool setSamplingPeriod(int timerFd, long milliseconds);

bool takeSample(Monitor *monitor);

int monitorLoop(Monitor *monitor, int commandFd, int signalFd, bool isDaemonMode);

int createSignalFd(void);

int createCommandFd(const char *fifoPath);

int startMonitor(Monitor *monitor, bool isDaemonMode);

bool detachDaemon(const char *backupPath);

int runMonitor(long pid, const char *backupPath, bool isDaemonMode);

#endif
