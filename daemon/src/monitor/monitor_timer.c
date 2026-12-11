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

bool monitor_time_before(struct timespec left,
                         struct timespec right) {
    return left.tv_sec < right.tv_sec || (left.tv_sec == right.tv_sec && left.tv_nsec < right.tv_nsec);
}

int monitor_poll_timeout(struct timespec now,
                         struct timespec deadline) {
    if (!monitor_time_before(now, deadline))
        return 0;

    time_t seconds = deadline.tv_sec - now.tv_sec;
    long nanoseconds = deadline.tv_nsec - now.tv_nsec;
    if (nanoseconds < 0) {
        --seconds;
        nanoseconds += 1000000000L;
    }
    return (int)(seconds * 1000 + (nanoseconds + 999999L) / 1000000L);
}
