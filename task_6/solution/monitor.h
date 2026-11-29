#ifndef CWD_CHANGES_MONITOR
#define CWD_CHANGES_MONITOR

#include <sys/types.h>

typedef struct {
    pid_t targetPid;
    const char *socketPath;
} MonitorContext;

int runMonitor(void *context);

#endif /* CWD_CHANGES_MONITOR */
