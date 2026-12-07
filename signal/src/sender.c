#include "file_transfer.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int parse_receiver_pid(const char *text, pid_t *receiver_pid) {
    char *end = NULL;
    errno = 0;
    long pid = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || pid <= 0 ||
        pid > INT_MAX || pid == (long)getpid()) {
        return 1;
    }

    *receiver_pid = (pid_t)pid;
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s RECEIVER_PID INPUT_FILE\n", argv[0]);
        return 1;
    }

    pid_t receiver_pid;
    if (parse_receiver_pid(argv[1], &receiver_pid) != 0) {
        fprintf(stderr, "Invalid receiver PID: %s\n", argv[1]);
        return 1;
    }

    return send_file(receiver_pid, argv[2]);
}
