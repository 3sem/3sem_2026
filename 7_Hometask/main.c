#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "client.h"
#include "server.h"

int main(int argc, char **argv) {
    assert(argv);

    if (argc == 3 && strcmp(argv[1], "server") == 0) {
        return runServer(argv[2]);
    }
    if (argc == 5 && strcmp(argv[1], "client") == 0) {
        return runClient(argv[2], argv[3], argv[4]);
    }

    fprintf(stderr, "Usage: %s server <registration_fifo>\n"
                    "       %s client <registration_fifo> <filename> <output>\n",
            argv[0], argv[0]);
    return EXIT_FAILURE;
}
