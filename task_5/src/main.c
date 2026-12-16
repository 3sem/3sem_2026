#define _POSIX_C_SOURCE 200809L

#include "transport.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int ParsePid(const char *text, pid_t *out_pid)
{
    if (text == NULL || text[0] == '\0') {
        return -1;
    }

    char *end_ptr = NULL;
    errno = 0;
    long parsed_value = strtol(text, &end_ptr, 10);
    if (errno != 0 || end_ptr == text || *end_ptr != '\0') {
        return -1;
    }
    if (parsed_value <= 0 || parsed_value > INT_MAX) {
        return -1;
    }

    *out_pid = (pid_t)parsed_value;
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc > 2) {
        fprintf(stderr, "usage: %s [partner_pid]\n", argv[0]);
        return 1;
    }

    setvbuf(stdout, NULL, _IONBF, 0);
    if (SetupSignals() < 0) {
        perror("SetupSignals");
        return 1;
    }

    printf("my pid: %ld\n", (long)getpid());

    if (argc == 2) {
        pid_t target_pid = 0;
        if (ParsePid(argv[1], &target_pid) < 0) {
            fprintf(stderr, "invalid partner pid: %s\n", argv[1]);
            return 1;
        }

        SetPartner(target_pid);
        if (SendMessage("") < 0) {
            fprintf(stderr, "cannot reach process %s\n", argv[1]);
            return 1;
        }
        printf("connected to %ld\n", (long)GetPartner());
    } else {
        printf("waiting for partner: run ./build/chat %ld in another terminal\n", (long)getpid());
    }

    char line[MAX_MESSAGE];
    printf("> ");
    while (fgets(line, sizeof(line), stdin) != NULL) {
        line[strcspn(line, "\n")] = '\0';

        if (strcmp(line, "/exit") == 0) {
            break;
        }
        if (GetPartner() == 0) {
            printf("no partner yet\n> ");
            continue;
        }
        if (line[0] != '\0') {
            if (SendMessage(line) < 0) {
                printf("partner left\n");
                break;
            }
        }
        printf("> ");
    }

    printf("\nbye\n");
    return 0;
}