#include "channel.h"

#include <errno.h>
#include <time.h>

static sigset_t signals;

int prepare_channel(void)
{
    sigemptyset(&signals);
    sigaddset(&signals, SIGRTMIN);
    return sigprocmask(SIG_BLOCK, &signals, NULL);
}

int send_word(pid_t peer, int word)
{
    union sigval value = {.sival_int = word};
    struct timespec pause_time = {.tv_nsec = 10000000};
    for (int attempt = 0; attempt < 500; ++attempt) {
        if (sigqueue(peer, SIGRTMIN, value) == 0)
            return 0;
        if (errno != EAGAIN)
            return -1;
        nanosleep(&pause_time, NULL);
    }
    errno = EAGAIN;
    return -1;
}

int receive_word(pid_t *peer, int *word)
{
    struct timespec timeout = {.tv_sec = 15};
    siginfo_t info;
    for (;;) {
        int result = *peer == 0 ? sigwaitinfo(&signals, &info)
                                : sigtimedwait(&signals, &info, &timeout);
        if (result == -1) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN)
                errno = ETIMEDOUT;
            return -1;
        }
        if (info.si_code != SI_QUEUE || info.si_pid <= 0 ||
            (*peer != 0 && *peer != info.si_pid))
            continue;
        *peer = info.si_pid;
        *word = info.si_value.sival_int;
        return 0;
    }
}
