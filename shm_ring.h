#ifndef SHM_RING_H
#define SHM_RING_H

#include "ipc_common.h"

#define CHUNK_BYTES (64 * 1024)
#define RING_SLOTS  16

#define SIG_DATA_READY (SIGRTMIN + 1)
#define SIG_SLOT_FREE  (SIGRTMIN + 2)

#define EOF_MARKER (-1)

typedef struct {
    size_t data_len;
    uint8_t payload[CHUNK_BYTES];
} DataChunk;

typedef struct {
    DataChunk slots[RING_SLOTS];
    volatile sig_atomic_t eof_reached;
    volatile sig_atomic_t transfer_aborted;
} ShmRingBuffer;

void block_rt_signals(sigset_t *old_mask);
void send_slot_signal(pid_t target_pid, int sig_num, int slot_idx);
int wait_slot_signal(const sigset_t *wait_mask, int expected_sig);

#endif /* SHM_RING_H */