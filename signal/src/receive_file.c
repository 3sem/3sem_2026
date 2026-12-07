#include "file_transfer.h"
#include "signal_channel.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

static int receive_word(const sigset_t *signals, pid_t *sender_pid, int *word) {
    siginfo_t info;
    if (wait_transfer_signal(signals, &info) == -1) {
        perror("Wait for SIGRTMIN");
        return 1;
    }
    if (info.si_code != SI_QUEUE || info.si_pid <= 0 ||
        (*sender_pid != 0 && info.si_pid != *sender_pid)) {
        fprintf(stderr, "Invalid sender signal\n");
        return 1;
    }

    *sender_pid = info.si_pid;
    *word = info.si_value.sival_int;
    return 0;
}

static int send_ack(pid_t sender_pid, int word) {
    if (send_transfer_word(sender_pid, word) == -1) {
        perror("Send ACK");
        return 1;
    }
    return 0;
}

static int write_all(int fd, const unsigned char *data, size_t size) {
    while (size > 0) {
        ssize_t written = write(fd, data, size);
        if (written == -1 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            if (written == 0) {
                errno = EIO;
            }
            perror("Write output file");
            return 1;
        }
        data += written;
        size -= (size_t)written;
    }
    return 0;
}

static int receive_blocks(int output_fd, const sigset_t *signals,
                          pid_t *sender_pid) {
    for (;;) {
        int size;
        if (receive_word(signals, sender_pid, &size) != 0) {
            return 1;
        }
        if (size == 0) {
            return 0;
        }
        if (size < 0 || (size_t)size > sizeof(int)) {
            fprintf(stderr, "Invalid block size: %d\n", size);
            return 1;
        }

        int word;
        const unsigned char *data = (const unsigned char *)&word;
        if (receive_word(signals, sender_pid, &word) != 0 ||
            write_all(output_fd, data, (size_t)size) != 0 ||
            send_ack(*sender_pid, word) != 0) {
            return 1;
        }
    }
}

int receive_file(const char *output_path) {
    sigset_t signals;
    if (block_transfer_signal(&signals) == -1) {
        perror("Block SIGRTMIN");
        return 1;
    }

    int output_fd = open(output_path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (output_fd == -1) {
        perror("Open output file");
        return 1;
    }

    int result = 1;
    pid_t sender_pid = 0;
    if (printf("Receiver PID: %ld\n", (long)getpid()) < 0 ||
        fflush(stdout) == EOF) {
        perror("Print receiver PID");
    } else {
        result = receive_blocks(output_fd, &signals, &sender_pid);
    }

    if (close(output_fd) == -1) {
        perror("Close output file");
        return 1;
    }
    if (result != 0) {
        return result;
    }
    return send_ack(sender_pid, 0);
}
