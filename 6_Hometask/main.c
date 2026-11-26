#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "consts.h"
#include "fileFuncs.h"
#include "backup.h"

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <PID> <backup-directory>\n", argv[0]);
        return EXIT_FAILURE;
    }

    char *endptr = NULL;
    errno = 0;
    long pid = strtol(argv[1], &endptr, 10);
    if (errno == ERANGE || endptr == argv[1] || *endptr != '\0' ||
        pid <= 0 || pid > INT_MAX) {
        fprintf(stderr, "Invalid PID: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    char cwd[PATH_MAX] = {};
    errorCode_t error = getProcessWorkingDir(pid, cwd);
    if (error != errSUCCESS) {
        return EXIT_FAILURE;
    }

    error = initBackup(cwd, argv[2]);
    return error == errSUCCESS ? EXIT_SUCCESS : EXIT_FAILURE;
}
