#include "signal_channel.h"

#include <time.h>

int block_transfer_signal(sigset_t *signals) {
    if (sigemptyset(signals) == -1 || sigaddset(signals, SIGRTMIN) == -1) {
        return -1;
    }
    return sigprocmask(SIG_BLOCK, signals, NULL);
}

int send_transfer_word(pid_t target_pid, int word) {
    const union sigval value = {.sival_int = word};
    return sigqueue(target_pid, SIGRTMIN, value);
}

int wait_transfer_signal(const sigset_t *signals, siginfo_t *info) {
    const struct timespec timeout = {.tv_sec = 50};
    return sigtimedwait(signals, info, &timeout);
}
