#ifndef COMMON_H
#define COMMON_H
#include <signal.h>
#include <errno.h>
#include <time.h>

#define END 256
#define ACK 257

static int block_signal(sigset_t* set)
{
    if (sigemptyset(set) == -1 || sigaddset(set, SIGRTMIN) == -1)
        return -1;
    return sigprocmask(SIG_BLOCK, set, NULL);
}

static int send_value(pid_t pid, int value)
{
    union sigval data = {.sival_int = value};
    return sigqueue(pid, SIGRTMIN, data);
}

static int receive_value(const sigset_t* set, siginfo_t* info)
{
    struct timespec timeout = {30, 0};
    int result;
    do {
        result = sigtimedwait(set, info, &timeout);
    } while (result == -1 && errno == EINTR);
    if (result == -1)
        return -1;
    if (info->si_code != SI_QUEUE) {
        errno = EPROTO;
        return -1;
    }
    return info->si_value.sival_int;
}
#endif
