#ifndef MONITOR_H
#define MONITOR_H

#include <stdbool.h>

bool run_monitor(long pid,
                 const char* history_directory,
                 long period_ms,
                 long max_snapshots);

/* Takes ownership of the startup status descriptor. */
bool run_monitor_detached(long pid,
                          const char* history_directory,
                          long period_ms,
                          long max_snapshots,
                          int startup_fd);

#endif
