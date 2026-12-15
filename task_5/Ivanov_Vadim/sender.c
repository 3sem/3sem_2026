#include "channel.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int send_block(pid_t receiver, const unsigned char *data, size_t length)
{
    if (send_word(receiver, (int)length) == -1)
        return -1;
    for (size_t offset = 0; offset < length; offset += sizeof(int)) {
        int word = 0;
        size_t count = length - offset;
        if (count > sizeof(word))
            count = sizeof(word);
        memcpy(&word, data + offset, count);
        if (send_word(receiver, word) == -1)
            return -1;
    }
    int reply;
    if (receive_word(&receiver, &reply) == -1)
        return -1;
    if (reply != (int)length) {
        errno = EIO;
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s RECEIVER_PID INPUT\n", argv[0]);
        return 1;
    }
    char *end;
    errno = 0;
    long number = strtol(argv[1], &end, 10);
    if (errno || *end || number <= 1 || number > INT_MAX) {
        fprintf(stderr, "Invalid receiver PID\n");
        return 1;
    }
    pid_t receiver = (pid_t)number;
    if (prepare_channel() == -1) {
        perror("sigprocmask");
        return 1;
    }
    FILE *input = fopen(argv[2], "rb");
    if (!input) {
        perror(argv[2]);
        return 1;
    }
    int result = 0;
    unsigned char data[BLOCK_SIZE];
    for (;;) {
        size_t length = fread(data, 1, sizeof(data), input);
        if (ferror(input)) {
            perror("read input");
            send_word(receiver, -1);
            result = 1;
            break;
        }
        if (send_block(receiver, data, length) == -1) {
            perror("send block");
            result = 1;
            break;
        }
        if (length == 0)
            break;
    }
    fclose(input);
    return result;
}
