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

errorCode_t backupFile(const char *srcPath, const char *dstPath) {
    assert(srcPath);
    assert(dstPath);

    struct stat info = {0};
    if (lstat(srcPath, &info) == -1) {
        perror(srcPath);
        return errLSTAT;
    }

    if (S_ISDIR(info.st_mode)) {
        return backupDir(srcPath, dstPath);
    } else if (S_ISREG(info.st_mode)) {
        return cpFile(srcPath, dstPath);
    }

    return errSUCCESS;
}

errorCode_t expandPath(char *path, const char *dirPath, const char *dirEntryName) {
    assert(dirEntryName);
    assert(dirPath);
    assert(path);

    int numOfPrinted = snprintf(path, PATH_MAX, "%s/%s", dirPath, dirEntryName);
    if (numOfPrinted < 0) {
        perror("snprintf");
        return errFORMAT;
    }
    if ((size_t)numOfPrinted >= PATH_MAX) {
        fprintf(stderr, "path too long: %s/%s\n", dirPath, dirEntryName);
        return errLONG_PATH;
    }

    return errSUCCESS;
}

errorCode_t backupDir(const char *srcPath, const char *dstPath) {
    assert(srcPath);
    assert(dstPath);

    DIR *srcDir = opendir(srcPath);
    if (!srcDir) {
        perror(srcPath);
        return errOPENDIR;
    }

    if (mkdir(dstPath, 0700) == -1) {
        perror(dstPath);
        if (closedir(srcDir) == -1) {
            perror("closedir");
        }
        return errMKDIR;
    }

    errorCode_t result = errSUCCESS;

    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(srcDir);
        if (!entry) {
            if (errno != 0) {
                perror("readdir");
                if (result == errSUCCESS) {
                    result = errREADDIR;
                }
            }
            break;
        }

        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
            continue;
        }

        char srcFilePath[PATH_MAX] = {};
        char dstFilePath[PATH_MAX] = {};

        errorCode_t error = expandPath(srcFilePath, srcPath, entry->d_name);
        if (error == errSUCCESS) {
            error = expandPath(dstFilePath, dstPath, entry->d_name);
        }
        if (error == errSUCCESS) {
            error = backupFile(srcFilePath, dstFilePath);
        }
        if (result == errSUCCESS && error != errSUCCESS) {
            result = error;
        }
    }

    if (closedir(srcDir) == -1) {
        perror("closedir");
        if (result == errSUCCESS) {
            result = errCLOSEDIR;
        }
    }
    return result;
}

errorCode_t initBackup(const char *sourceDir, const char *backupDirPath) {
    assert(sourceDir);
    assert(backupDirPath);

    errorCode_t error = errSUCCESS;

    if (mkdir(backupDirPath, 0700) == -1) {
        perror(backupDirPath);
        return errMKDIR;
    }

    char samplesDirPath[PATH_MAX] = {0};
    error = expandPath(samplesDirPath, backupDirPath, "samples/");
    if (error != errSUCCESS) {
        return error;
    }

    if (mkdir(samplesDirPath, 0700) == -1) {
        perror(samplesDirPath);
        return errMKDIR;
    }

    char initialDirPath[PATH_MAX] = {0};
    error = expandPath(initialDirPath, backupDirPath, "initial/");
    if (error != errSUCCESS) {
        return error;
    }
    error = backupDir(sourceDir, initialDirPath);
    if (error != errSUCCESS) {
        return error;
    }

    char previousDirPath[PATH_MAX] = {0};
    error = expandPath(previousDirPath, backupDirPath, "previous/");
    if (error != errSUCCESS) {
        return error;
    }
    error = backupDir(sourceDir, previousDirPath);
    if (error != errSUCCESS) {
        return error;
    }

    return errSUCCESS;
}
