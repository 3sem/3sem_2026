#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

    char path[PATH_MAX] = {0};
    error = expandPath(path, backupDirPath, "samples");
    if (error != errSUCCESS) {
        return error;
    }

    if (mkdir(path, 0700) == -1) {
        perror(path);
        return errMKDIR;
    }

    char initialDirPath[PATH_MAX] = {0};
    error = expandPath(initialDirPath, backupDirPath, "initial");
    if (error != errSUCCESS) {
        return error;
    }
    error = backupDir(sourceDir, initialDirPath);
    if (error != errSUCCESS) {
        return error;
    }

    error = expandPath(path, backupDirPath, "previous");
    if (error != errSUCCESS) {
        return error;
    }
    error = backupDir(initialDirPath, path);
    if (error != errSUCCESS) {
        return error;
    }

    return errSUCCESS;
}

errorCode_t sampleFile(const char *previousPath,
                       const char *currentPath,
                       const char *diffPath) {
    assert(previousPath);
    assert(currentPath);
    assert(diffPath);

    errorCode_t error = createDiff(previousPath, currentPath, diffPath);
    if (error != errSUCCESS) {
        return error;
    }

    struct stat info = {0};
    if (stat(diffPath, &info) == -1) {
        perror(diffPath);
        return errSTAT;
    }
    if (info.st_size == 0 && unlink(diffPath) == -1) {
        perror(diffPath);
        return errUNLINK;
    }
    return errSUCCESS;
}

errorCode_t sampleDirectory(const char *previousDir,
                            const char *currentDir,
                            const char *sampleDir) {
    assert(previousDir);
    assert(currentDir);
    assert(sampleDir);

    DIR *dir = opendir(currentDir);
    if (dir == NULL) {
        perror(currentDir);
        return errOPENDIR;
    }
    if (mkdir(sampleDir, 0700) == -1) {
        perror(sampleDir);
        if (closedir(dir) == -1) {
            perror("closedir");
        }
        return errMKDIR;
    }

    errorCode_t result = errSUCCESS;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (entry == NULL) {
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

        char previousPath[PATH_MAX];
        char currentPath[PATH_MAX];
        char samplePath[PATH_MAX];
        errorCode_t error = expandPath(previousPath, previousDir, entry->d_name);
        if (error == errSUCCESS) {
            error = expandPath(currentPath, currentDir, entry->d_name);
        }
        if (error == errSUCCESS) {
            error = expandPath(samplePath, sampleDir, entry->d_name);
        }
        if (error != errSUCCESS) {
            if (result == errSUCCESS) {
                result = error;
            }
            continue;
        }

        struct stat previousInfo = {0};
        struct stat currentInfo = {0};
        if (lstat(currentPath, &currentInfo) == -1) {
            perror(currentPath);
            error = errLSTAT;
        } else if (lstat(previousPath, &previousInfo) == -1) {
            if (errno != ENOENT) {
                perror(previousPath);
                error = errLSTAT;
            }
        } else if (S_ISDIR(currentInfo.st_mode) && S_ISDIR(previousInfo.st_mode)) {
            error = sampleDirectory(previousPath, currentPath, samplePath);
        } else if (S_ISREG(currentInfo.st_mode) && S_ISREG(previousInfo.st_mode)) {
            error = sampleFile(previousPath, currentPath, samplePath);
        }
        if (result == errSUCCESS && error != errSUCCESS) {
            result = error;
        }
    }

    if (closedir(dir) == -1) {
        perror("closedir");
        if (result == errSUCCESS) {
            result = errCLOSEDIR;
        }
    }
    return result;
}
