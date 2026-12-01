#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "commands.h"
#include "consts.h"
#include "monitor.h"

int main(int argc, char **argv) {
    assert(argv);

    bool isDaemonMode = false;
    int option = getopt(argc, argv, "di");
    if (option == 'd' || option == 'i') {
        isDaemonMode = option == 'd';
        option = getopt(argc, argv, "di");
    }

    long pid = 0;
    if (option != -1 || argc - optind != 2 ||
        !parseNumber(argv[optind], MIN_PROCESS_PID, &pid)) {
        fprintf(stderr, "Usage: %s [-i|-d] <pid> <new_backup_dir>\n", argv[0]);
        return EXIT_FAILURE;
    }
    return runMonitor(pid, argv[optind + 1], isDaemonMode);
}
