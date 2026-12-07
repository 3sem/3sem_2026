#ifndef SIGNAL_CHANNEL_H
#define SIGNAL_CHANNEL_H

#include <signal.h>
#include <sys/types.h>

int block_transfer_signal(sigset_t *signals);
int send_transfer_word(pid_t target_pid, int word);
int wait_transfer_signal(const sigset_t *signals, siginfo_t *info);

#endif
