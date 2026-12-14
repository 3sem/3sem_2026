#include "client/client.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc,
         char* argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <command-fifo> <filename> <output-file>\n", argv[0]);
        return EXIT_FAILURE;
    }

    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal SIGPIPE");
        return EXIT_FAILURE;
    }

    return download_file(argv[1], argv[2], argv[3]) ? EXIT_SUCCESS : EXIT_FAILURE;
}
