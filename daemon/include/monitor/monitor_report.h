#ifndef MONITOR_REPORT_H
#define MONITOR_REPORT_H

#include "monitor/monitor_history.h"

#include <stdio.h>

bool show_recent_samples(struct monitor_history_view history,
                         uintmax_t count,
                         FILE* reply);

#endif
