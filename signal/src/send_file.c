#include "file_transfer.h"
#include "signal_channel.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

static int send_word(pid_t receiver_pid, int word) {
    if (send_transfer_word(receiver_pid, word) == -1) {
        perror("Send SIGRTMIN");
        return 1;
    }
    return 0;
}

static int wait_for_ack(const sigset_t *signals, pid_t receiver_pid, int word) {
    siginfo_t reply;
    if (wait_transfer_signal(signals, &reply) == -1) {
        perror("Wait for ACK");
        return 1;
    }
    if (reply.si_code != SI_QUEUE || reply.si_pid != receiver_pid ||
        reply.si_value.sival_int != word) {
        fprintf(stderr, "Invalid ACK\n");
        return 1;
    }
    return 0;
}

static int send_blocks(int input_fd, pid_t receiver_pid,
                       const sigset_t *signals) {
    for (;;) {
        int word = 0;
        ssize_t bytes_read;
        do {
            bytes_read = read(input_fd, &word, sizeof(word));
        } while (bytes_read == -1 && errno == EINTR);

        if (bytes_read == -1) {
            perror("Read input file");
            return 1;
        }
        if (send_word(receiver_pid, (int)bytes_read) != 0) {
            return 1;
        }
        if (bytes_read == 0) {
            return wait_for_ack(signals, receiver_pid, 0);
        }
        if (send_word(receiver_pid, word) != 0 ||
            wait_for_ack(signals, receiver_pid, word) != 0) {
            return 1;
        }
    }
}

int send_file(pid_t receiver_pid, const char *input_path) {
    sigset_t signals;
    if (block_transfer_signal(&signals) == -1) {
        perror("Block SIGRTMIN");
        return 1;
    }

    int input_fd = open(input_path, O_RDONLY);
    if (input_fd == -1) {
        perror("Open input file");
        return 1;
    }

    int result = send_blocks(input_fd, receiver_pid, &signals);
    if (close(input_fd) == -1) {
        perror("Close input file");
        return 1;
    }
    return result;
}
