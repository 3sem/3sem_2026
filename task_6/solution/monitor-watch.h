#ifndef MONITOR_WATCH_H
#define MONITOR_WATCH_H

#include <stdint.h>
#include <sys/types.h>

typedef struct CwdWatch CwdWatch;

typedef struct {
    int fd;
    off_t start;
    off_t end;
} CwdJournalRange;

pid_t cwdWatchPid(const CwdWatch *watch);
int switchCwdWatch(CwdWatch *watch, pid_t targetPid);
CwdJournalRange cwdWatchSampleRange(const CwdWatch *watch, uint32_t sampleCount);

#endif
