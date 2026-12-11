#include "transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char* argv[])
{
    if (argc > 2) {
        fprintf(stderr, "usage: %s [partner_pid]\n", argv[0]);
        return 1;
    }

    setvbuf(stdout, NULL, _IONBF, 0);
    SetupSignals();
    printf("my pid: %d\n", getpid());

    if (argc == 2) {
        SetPartner(atoi(argv[1]));
        if (SendMessage("") < 0) {
            fprintf(stderr, "cannot reach process %s\n", argv[1]);
            return 1;
        }
        printf("connected to %d\n", GetPartner());
    } else {
        printf("waiting for partner: run ./chat %d in another terminal\n", getpid());
    }

    char line[MAX_MESSAGE];
    printf("> ");
    while (fgets(line, sizeof(line), stdin)) {
        line[strcspn(line, "\n")] = '\0';

        if (!strcmp(line, "/exit"))
            break;
        if (GetPartner() == 0) {
            printf("no partner yet\n> ");
            continue;
        }
        if (line[0] && SendMessage(line) < 0) {
            printf("partner left\n");
            break;
        }
        printf("> ");
    }
    printf("\nbye\n");
    return 0;
}
