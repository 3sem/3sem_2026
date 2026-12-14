#include "server/server.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc,
         char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <command-fifo>\n", argv[0]);
        return EXIT_FAILURE;
    }

    run_server(argv[1]);
    return EXIT_FAILURE;
}
