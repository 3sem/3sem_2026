#ifndef MONITOR_CONTROL_H
#define MONITOR_CONTROL_H

#include "monitor-watch.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int fd;
    int64_t deadline;
    uint8_t request[1 + sizeof(uint32_t)];
    size_t received;
    int diffFd;
    off_t diffOffset;
    off_t diffEnd;
} ControlClient;

typedef struct {
    int listenerFd;
    const char *socketPath;
    ControlClient client;
    int periodMs;
    int64_t nextSample;
    bool stopping;
} MonitorControl;

int64_t monitorNowMs(void);
int openMonitorControl(MonitorControl *control, const char *socketPath, int periodMs);
int pollMonitorControl(MonitorControl *control, CwdWatch *watch, int64_t now);
void closeMonitorControl(MonitorControl *control);

#endif
