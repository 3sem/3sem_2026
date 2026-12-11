#include "monitor/monitor_timer.h"

struct timespec add_timer_period(struct timespec time,
                                 long milliseconds) {
    time.tv_sec += milliseconds / 1000;
    time.tv_nsec += (milliseconds % 1000) * 1000000L;
    if (time.tv_nsec >= 1000000000L) {
        ++time.tv_sec;
        time.tv_nsec -= 1000000000L;
    }
    return time;
}
