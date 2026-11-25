#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <unistd.h>

#include "consts.h"
#include "fileFuncs.h"

errorCode_t cpFile(const char *srcFilePath, const char *dstFilePath) {
    assert(srcFilePath);
    assert(dstFilePath);

    FILE *src = fopen(srcFilePath, "rb");
    if (!src) {
        perror(srcFilePath);
        return errOPEN;
    }

    FILE *dst = fopen(dstFilePath, "wb");
    if (!dst) {
        perror(dstFilePath);
        if (fclose(src) == EOF) {
            perror("fclose source");
        }
        return errOPEN;
    }

    errorCode_t result = errSUCCESS;
    char buffer[FILE_CP_BUFFER_SIZE] = {};
    for (;;) {
        size_t count = fread(buffer, 1, sizeof(buffer), src);
        if (ferror(src)) {
            perror("fread");
            result = errREAD;
            break;
        }
        if (count == 0) {
            break;
        }
        if (fwrite(buffer, 1, count, dst) != count) {
            perror("fwrite");
            result = errWRITE;
            break;
        }
    }

    if (fclose(src) == EOF) {
        perror("fclose source");
        if (result == errSUCCESS) {
            result = errCLOSE;
        }
    }
    if (fclose(dst) == EOF) {
        perror("fclose destination");
        if (result == errSUCCESS) {
            result = errCLOSE;
        }
    }
    return result;
}

errorCode_t getProcessWorkingDir(long pid, char *cwd) {
    assert(cwd);
    assert(sizeof(cwd) >= PATH_MAX);

    char dirPath[PATH_MAX];
    int n = snprintf(dirPath, sizeof(dirPath), "/proc/%ld/cwd", pid);
    if (n < 0) {
        perror("snprintf");
        return errFORMAT;
    }
    if ((size_t)n >= sizeof(dirPath)) {
        fprintf(stderr, "Path to /proc entry is too long\n");
        return errLONG_PATH;
    }

    ssize_t length = readlink(dirPath, cwd, PATH_MAX - 1);
    if (length == -1) {
        perror(dirPath);
        return errREADLINK;
    }
    if ((size_t)length >= PATH_MAX - 1) {
        fprintf(stderr, "Working directory path is too long\n");
        return errLONG_PATH;
    }
    cwd[length] = '\0';

    return errSUCCESS;
}

