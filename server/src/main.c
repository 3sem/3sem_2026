#include "server/server.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc,
         char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <command-fifo>\n", argv[0]);
        return EXIT_FAILURE;
    }

    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal SIGPIPE");
        return EXIT_FAILURE;
    }

    run_server(argv[1]);
    return EXIT_FAILURE;
}
