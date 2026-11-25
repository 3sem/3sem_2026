#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <assert.h>

#include "consts.h"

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

int listRegularFiles(const char *dirPath);

int backupFile(char* srcPath, char* dstPath) {
    assert(srcPath);
    assert(dstPath);

    struct stat info = {};
    if (lstat(srcPath, &info) == -1) {
        perror(srcPath);
        return errLSTAT;
    }

    if (S_ISDIR(fileInfo.st_mode)) {
        if (backupDir(srcPath, dstPath) != 0) {
            return 1;
        }
    } else if (S_ISREG(fileInfo.st_mode)) {
        cpFile(srcPath, dstPath);
    }

    return errSUCCESS;
}

errorCode_t expandPath(struct dirent* dirEntry, char* path) {
    assert(dirEntry);
    assert(path);

    int numOfPrinted = snprintf(path, sizeof(path), "%s/%s", path, dirEntry->d_name);
    if (numOfPrinted < 0 || (size_t)numOfPrinted >= sizeof(path)) {
        fprintf(stderr, "path too long: %s/%s\n", path, entry->d_name);
        return errLONG_PATH;
    }

    return errSUCCESS;
}

int backupDir(char* srcPath, char* dstPath) {
    assert(srcPath);
    assert(dstPath);

    DIR *srcDir = opendir(srcPath);
    if (!srcDir) {
        perror(srcPath);
        return 1;
    }

    if (mkdir(dstPath, 0700) == -1) {
        perror(dstDir);
        return -1;
    }

    int result = 0;

    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(srcDir);
        if (!entry) {
            if (errno != 0) {
                perror("readdir");
                result = errREADDIR;
            }
            break;
        }

        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
            continue;
        }

        if (expandPath(entry, srcPath) != errSUCCESS) {
            result = errLONG_PATH;
            continue;
        }
        if (expandPath(entry, dstPath) != errSUCCESS) {
            result = errLONG_PATH;
            continue;
        }

        if (backupFile(&info, srcPath, dstPath) != errSUCCESS) {
            result = 1;
            continue;
        }
    }

    if (closedir(srcDir) == -1) {
        perror("closedir");
        result = errCLOSEDIR;
    }
    return result;
}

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

    if (listRegularFiles(cwd) != 0) {
        return errEXIT_FAILURE;
    }
    return 0;
}

