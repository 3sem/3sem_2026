#ifndef MONITOR_TIMER_H
#define MONITOR_TIMER_H

#include <stdbool.h>
#include <time.h>

struct timespec add_timer_period(struct timespec time,
                                 long milliseconds);

bool monitor_time_before(struct timespec left,
                         struct timespec right);
int monitor_poll_timeout(struct timespec now,
                         struct timespec deadline);

#endif
