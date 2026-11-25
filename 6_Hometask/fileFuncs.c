#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <unistd.h>

#include "consts.h"
#include "fileFuncs.h"

int cpFile(const char* srcFilePath, const char* dstFilePath) {
    assert(srcFilePath);
    assert(dstFilePath);

    FILE *src = fopen(srcFilePath, "rb");
    if (src == NULL) {
        perror(srcFilePath);
        return -1;
    }

    FILE *dst = fopen(dstFilePath, "wb");
    if (dst == NULL) {
        perror(dstFilePath);
        fclose(src);
        return -1;
    }

    int result = 0;
    char buffer[8192];
    size_t count;

    while ((count = fread(buffer, 1, sizeof(buffer), src)) > 0) {
        if (fwrite(buffer, 1, count, dst) != count) {
            perror("fwrite");
            result = -1;
            break;
        }
    }

    if (ferror(src)) {
        perror("fread");
        result = -1;
    }
    if (fclose(src) == EOF) {
        perror("fclose source");
        result = -1;
    }
    if (fclose(dst) == EOF) {
        perror("fclose destination");
        result = -1;
    }
    return result;
}

int getProcessWorkingDir(long pid, char *cwd, size_t cwdSize) {
    assert(cwd);
    if (cwdSize < 2) {
        fprintf(stderr, "Working directory buffer is too small\n");
        return errEXIT_FAILURE;
    }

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

