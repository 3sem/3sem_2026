#ifndef MONITOR_HISTORY_H
#define MONITOR_HISTORY_H

#include <stdbool.h>
#include <stdint.h>

struct monitor_history;

/* The directory is borrowed until the history changes or closes. */
struct monitor_history_view {
    const char* directory;
    uintmax_t base_number;
    uintmax_t latest_number;
    long pid;
};

enum monitor_pid_result {
    MONITOR_PID_ERROR,
    MONITOR_PID_UNCHANGED,
    MONITOR_PID_CHANGED,
    MONITOR_PID_FATAL,
};

struct monitor_history* open_monitor_history(const char* root,
                                             long pid,
                                             long max_snapshots);
bool close_monitor_history(struct monitor_history* history);
bool record_monitor_sample(struct monitor_history* history);
enum monitor_pid_result change_monitor_pid(struct monitor_history* history,
                                           long pid);
struct monitor_history_view current_monitor_history(const struct monitor_history* history);

#endif
