#ifndef MONITOR_H
#define MONITOR_H

#include "backup.h"

typedef struct {
    Backup backup;
    char data_dir[PATH_MAX];
    char control_fifo[PATH_MAX];
    char reply_fifo[PATH_MAX];
    int pid;
    int period_ms;
    int interactive;
    int running;
} Monitor;

int GetProcessDir(int pid, char* out);
int MonitorStart(Monitor* m, int pid, const char* watch_dir);
void MonitorRun(Monitor* m);
void MonitorStop(Monitor* m);
int SendCommand(const char* data_dir, const char* command);

#endif
