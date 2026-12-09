#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <unistd.h>
#include "common.h"

int main(int argc, char** argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s OUTPUT_FILE\n", argv[0]);
        return 1;
    }

    sigset_t set;
    if (block_signal(&set) == -1) {
        perror("signal mask");
        return 1;
    }

    FILE* out = fopen(argv[1], "wbx");
    if (!out) {
        perror("output");
        return 1;
    }

    printf("Receiver PID: %ld\n", (long)getpid());
    fflush(stdout);
    pid_t sender = 0;

    for (;;) {
        siginfo_t info;
        int value = receive_value(&set, &info);
        if (value == -1) {
            perror("receive");
            break;
        }

        if (!sender)
            sender = info.si_pid;
        if (info.si_pid != sender || value < 0 || value > END) {
            fprintf(stderr, "Invalid signal\n");
            break;
        }

        if (value == END) {
            if (fclose(out) == EOF) {
                perror("close");
                unlink(argv[1]);
                return 1;
            }
            if (send_value(sender, ACK) == -1) {
                perror("ACK");
                return 1;
            }
            return 0;
        }

        if (fputc(value, out) == EOF) {
            perror("write");
            break;
        }

        if (send_value(sender, ACK) == -1) {
            perror("ACK");
            break;
        }
    }

    fclose(out);
    unlink(argv[1]);
    return 1;
}
