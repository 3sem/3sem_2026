#ifndef DAEMONIZE_H
#define DAEMONIZE_H

#include <stdbool.h>

bool start_monitor_daemon(long pid,
                          const char* history_directory,
                          long period_ms,
                          long max_snapshots);
bool redirect_daemon_streams(const char* history_directory);

char* publish_daemon_pid(const char* directory);
bool notify_monitor_ready(int* startup_fd);

#endif
