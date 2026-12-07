#include "file_transfer.h"

#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s OUTPUT_FILE\n", argv[0]);
        return 1;
    }

    return receive_file(argv[1]);
}
