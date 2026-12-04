#include "shm_ring.h"

void block_rt_signals(sigset_t *old_mask) {
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIG_DATA_READY);
    sigaddset(&mask, SIG_SLOT_FREE);

    if (sigprocmask(SIG_BLOCK, &mask, old_mask) == -1) {
        DIE("sigprocmask");
    }
}

void send_slot_signal(pid_t target_pid, int sig_num, int slot_idx) {
    union sigval payload;
    payload.sival_int = slot_idx;

    while (sigqueue(target_pid, sig_num, payload) == -1) {
        if (errno == EAGAIN) {
            sched_yield();
            continue;
        }
        DIE("sigqueue");
    }
}

int wait_slot_signal(const sigset_t *wait_mask, int expected_sig) {
    siginfo_t info;

    while (1) {
        int sig = sigwaitinfo(wait_mask, &info);
        if (sig == -1) {
            if (errno == EINTR) {
                continue;
            }
            DIE("sigwaitinfo");
        }
        if (sig == expected_sig) {
            return info.si_value.sival_int;
        }
    }
}