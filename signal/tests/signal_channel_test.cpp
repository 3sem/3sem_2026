#include <gtest/gtest.h>

#include <unistd.h>

extern "C" {
#include "signal_channel.h"
}

TEST(SignalChannel, KeepsQueuedValueWhileSignalIsBlocked) {
    sigset_t original_mask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &original_mask), 0);
    struct RestoreSignalMask {
        const sigset_t &mask;
        ~RestoreSignalMask() { sigprocmask(SIG_SETMASK, &mask, nullptr); }
    } restore{original_mask};

    sigset_t signals;
    ASSERT_EQ(block_transfer_signal(&signals), 0);

    sigset_t current_mask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &current_mask), 0);
    ASSERT_EQ(sigismember(&current_mask, SIGRTMIN), 1);

    constexpr int word = -42;
    const pid_t pid = getpid();
    ASSERT_EQ(send_transfer_word(pid, word), 0);

    sigset_t pending;
    ASSERT_EQ(sigpending(&pending), 0);
    EXPECT_EQ(sigismember(&pending, SIGRTMIN), 1);

    siginfo_t info{};
    ASSERT_EQ(wait_transfer_signal(&signals, &info), SIGRTMIN);
    EXPECT_EQ(info.si_code, SI_QUEUE);
    EXPECT_EQ(info.si_pid, pid);
    EXPECT_EQ(info.si_value.sival_int, word);
}
