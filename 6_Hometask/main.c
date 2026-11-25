#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "consts.h"
#include "fileFuncs.h"

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <PID>\n", argv[0]);
        return errEXIT_FAILURE;
    }

    char *endptr = NULL;
    errno = 0;
    long pid = strtol(argv[1], &endptr, 10);
    if (errno == ERANGE || endptr == argv[1] || *endptr != '\0' ||
        pid <= 0 || pid > INT_MAX) {
        fprintf(stderr, "Invalid PID: %s\n", argv[1]);
        return errEXIT_FAILURE;
    }

    char cwd[PATH_MAX];
    if (getProcessWorkingDir(pid, cwd, sizeof(cwd)) != errSUCCESS) {
        return errEXIT_FAILURE;
    }

    return 0;
}

