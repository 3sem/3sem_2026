#ifndef DAEMON_IPC_H
#define DAEMON_IPC_H

#include "common.h"

void daemonize_process(void);
void run_monitor_loop(pid_t initial_pid, int initial_period_ms, int interactive);

#endif 

