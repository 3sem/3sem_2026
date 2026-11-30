#ifndef MONITOR_H
#define MONITOR_H

#include <limits.h>
#include <stdbool.h>

typedef struct {
    char backupPath[PATH_MAX];
    long pid;
    unsigned long sampleNumber;
    int timerFd;
    bool running;
} Monitor;

bool setSamplingPeriod(int timerFd, long milliseconds);
bool setMonitoredPid(Monitor *monitor, long pid);
int runMonitor(long pid, const char *backupPath, bool background);

#endif
