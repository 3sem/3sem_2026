#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "backup.h"
#include "consts.h"
#include "fileFuncs.h"

int backupFile(const char *srcPath, const char *dstPath) {
    assert(srcPath);
    assert(dstPath);

    struct stat info = {};
    if (lstat(srcPath, &info) == -1) {
        perror(srcPath);
        return errEXIT_FAILURE;
    }

    if (S_ISDIR(info.st_mode)) {
        if (backupDir(srcPath, dstPath) != 0) {
            return 1;
        }
    } else if (S_ISREG(info.st_mode)) {
        if (cpFile(srcPath, dstPath) != 0) {
            return errEXIT_FAILURE;
        }
    }

    return errSUCCESS;
}

enum errorCode_t expandPath(const struct dirent *dirEntry, const char *dirPath,
                            char *path) {
    assert(dirEntry);
    assert(dirPath);
    assert(path);

    int numOfPrinted = snprintf(path, PATH_MAX, "%s/%s", dirPath, dirEntry->d_name);
    if (numOfPrinted < 0 || (size_t)numOfPrinted >= PATH_MAX) {
        fprintf(stderr, "path too long: %s/%s\n", dirPath, dirEntry->d_name);
        return errLONG_PATH;
    }

    return errSUCCESS;
}

int backupDir(const char *srcPath, const char *dstPath) {
    assert(srcPath);
    assert(dstPath);

    DIR *srcDir = opendir(srcPath);
    if (!srcDir) {
        perror(srcPath);
        return 1;
    }

    if (mkdir(dstPath, 0700) == -1) {
        perror(dstPath);
        closedir(srcDir);
        return errEXIT_FAILURE;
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

        char srcFilePath[PATH_MAX];
        char dstFilePath[PATH_MAX];
        assert(sizeof(srcFilePath) >= PATH_MAX);
        assert(sizeof(dstFilePath) >= PATH_MAX);
        if (expandPath(entry, srcPath, srcFilePath) != errSUCCESS) {
            result = errLONG_PATH;
            continue;
        }
        if (expandPath(entry, dstPath, dstFilePath) != errSUCCESS) {
            result = errLONG_PATH;
            continue;
        }

        if (backupFile(srcFilePath, dstFilePath) != errSUCCESS) {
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

