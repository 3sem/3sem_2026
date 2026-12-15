#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "client.h"
#include "server.h"

int main(int argc, char **argv) {
    assert(argv);

    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal SIGPIPE");
        return EXIT_FAILURE;
    }

    if (argc == 3 && strcmp(argv[1], "server") == 0) {
        return runServer(argv[2]);
    }
    if (argc == 3 && strcmp(argv[1], "client") == 0) {
        return runClient(argv[2]);
    }

    fprintf(stderr, "Usage: %s server <registration_fifo>\n"
                    "       %s client <registration_fifo>\n",
            argv[0], argv[0]);
    return EXIT_FAILURE;
}
