#ifndef CHANNEL_H
#define CHANNEL_H

#include <signal.h>

enum { BLOCK_SIZE = 1024 };

int prepare_channel(void);
int send_word(pid_t peer, int word);
int receive_word(pid_t *peer, int *word);

#endif
