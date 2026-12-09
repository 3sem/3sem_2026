#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "common.h"

static int transfer(pid_t pid, const sigset_t* set, int value)
{
    if (send_value(pid, value) == -1)
        return -1;
    siginfo_t info;
    int reply = receive_value(set, &info);
    if (reply == -1)
        return -1;
    if (reply != ACK || info.si_pid != pid) {
        errno = EPROTO;
        return -1;
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s PID INPUT_FILE\n", argv[0]);
        return 1;
    }

    char* end;
    errno = 0;
    long n = strtol(argv[1], &end, 10);
    if (errno || end == argv[1] || *end || n <= 0 || n == getpid()) {
        fprintf(stderr, "Invalid PID\n");
        return 1;
    }

    FILE* limit = fopen("/proc/sys/kernel/pid_max", "r");
    long max;
    if (!limit) {
        perror("pid_max");
        return 1;
    }
    int ok = fscanf(limit, "%ld", &max);
    fclose(limit);
    if (ok != 1 || n >= max) {
        fprintf(stderr, "Invalid PID\n");
        return 1;
    }

    sigset_t set;
    if (block_signal(&set) == -1) {
        perror("signal mask");
        return 1;
    }

    FILE* in = fopen(argv[2], "rb");
    if (!in) {
        perror("input");
        return 1;
    }

    int c, result = 0;
    while ((c = fgetc(in)) != EOF) {
        if (transfer((pid_t)n, &set, c) == -1) {
            perror("transfer");
            result = 1;
            break;
        }
    }

    if (ferror(in)) {
        perror("read");
        result = 1;
    }

    fclose(in);
    if (!result && transfer((pid_t)n, &set, END) == -1) {
        perror("END");
        result = 1;
    }
    return result;
}
