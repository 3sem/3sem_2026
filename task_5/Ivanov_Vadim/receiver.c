#include "channel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int receive_file(pid_t *sender, FILE *output)
{
    unsigned char data[BLOCK_SIZE];
    for (;;) {
        int length;
        if (receive_word(sender, &length) == -1) {
            perror("receive length");
            return -1;
        }
        if (length == 0)
            return 0;
        if (length < 0 || length > BLOCK_SIZE) {
            fprintf(stderr, "Transfer cancelled or invalid block length\n");
            return -1;
        }
        for (size_t offset = 0; offset < (size_t)length; offset += sizeof(int)) {
            int word;
            if (receive_word(sender, &word) == -1) {
                perror("receive data");
                return -1;
            }
            size_t count = (size_t)length - offset;
            if (count > sizeof(word))
                count = sizeof(word);
            memcpy(data + offset, &word, count);
        }
        if (fwrite(data, 1, (size_t)length, output) != (size_t)length) {
            perror("write output");
            return -1;
        }
        if (send_word(*sender, length) == -1) {
            perror("send acknowledgement");
            return -1;
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s OUTPUT\n", argv[0]);
        return 1;
    }
    if (prepare_channel() == -1) {
        perror("sigprocmask");
        return 1;
    }
    char *temporary = malloc(strlen(argv[1]) + sizeof(".XXXXXX"));
    if (!temporary) {
        perror("malloc");
        return 1;
    }
    sprintf(temporary, "%s.XXXXXX", argv[1]);
    int descriptor = mkstemp(temporary);
    FILE *output = descriptor < 0 ? NULL : fdopen(descriptor, "wb");
    if (!output) {
        perror(argv[1]);
        if (descriptor >= 0) {
            close(descriptor);
            unlink(temporary);
        }
        free(temporary);
        return 1;
    }
    printf("%ld\n", (long)getpid());
    fflush(stdout);
    pid_t sender = 0;
    int result = receive_file(&sender, output);
    if (fclose(output) == EOF) {
        perror("close output");
        result = -1;
    }
    if (result == 0 && rename(temporary, argv[1]) == -1) {
        perror("rename output");
        result = -1;
    }
    if (result != 0)
        unlink(temporary);
    free(temporary);
    if (sender > 0 && send_word(sender, result) == -1) {
        perror("final acknowledgement");
        return 1;
    }
    return result == 0 ? 0 : 1;
}
