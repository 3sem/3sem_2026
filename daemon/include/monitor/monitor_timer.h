#ifndef MONITOR_TIMER_H
#define MONITOR_TIMER_H

#include <time.h>

struct timespec add_timer_period(struct timespec time,
                                 long milliseconds);

#endif
