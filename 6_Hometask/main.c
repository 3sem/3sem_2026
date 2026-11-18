#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int getProcessWorkingDir(long pid, char *cwd, size_t cwdSize) {
    char dirPath[PATH_MAX];
    int n = snprintf(dirPath, sizeof(dirPath), "/proc/%ld/cwd", pid);
    if (n < 0 || (size_t)n >= sizeof(dirPath)) {
        fprintf(stderr, "Path to /proc entry is too long\n");
        return 1;
    }

    ssize_t length = readlink(dirPath, cwd, cwdSize - 1);
    if (length == -1) {
        perror(dirPath);
        return 1;
    }
    if ((size_t)length >= cwdSize - 1) {
        fprintf(stderr, "Working directory path is too long\n");
        return 1;
    }
    cwd[length] = '\0';

    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <PID>\n", argv[0]);
        return 1;
    }

    char *endptr = NULL;
    errno = 0;
    long pid = strtol(argv[1], &endptr, 10);
    if (errno == ERANGE || endptr == argv[1] || *endptr != '\0' ||
        pid <= 0 || pid > INT_MAX) {
        fprintf(stderr, "Invalid PID: %s\n", argv[1]);
        return 1;
    }

    char cwd[PATH_MAX];
    if (getProcessWorkingDir(pid, cwd, sizeof(cwd)) != 0) {
        return 1;
    }

    printf("PID: %ld\nWorking directory: %s\n", pid, cwd);
    return 0;
}
