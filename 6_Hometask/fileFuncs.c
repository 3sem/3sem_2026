#define _XOPEN_SOURCE 700

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fileFuncs.h"

bool directoryContains(const char *directory, const char *path) {
    assert(directory);
    assert(path);

    size_t length = strlen(directory);
    return !strcmp(directory, "/") ||
           (!strncmp(path, directory, length) &&
            (path[length] == '/' || path[length] == '\0'));
}

errorCode_t expandPath(char *path, const char *directory, const char *name) {
    assert(path);
    assert(directory);
    assert(name);

    int length = snprintf(path, PATH_MAX, "%s/%s", directory, name);
    if (length < 0 || length >= PATH_MAX) {
        fprintf(stderr, "Cannot build path: %s/%s\n", directory, name);
        return errLONG_PATH;
    }
    return errSUCCESS;
}

errorCode_t removeTree(const char *path) {
    assert(path);

    struct stat info = {0};
    if (lstat(path, &info) == -1) {
        perror(path);
        return errLSTAT;
    }

    if (!S_ISDIR(info.st_mode)) {
        if (unlink(path) == -1) {
            perror(path);
            return errUNLINK;
        }
        return errSUCCESS;
    }

    DIR *dir = opendir(path);
    if (!dir) {
        perror(path);
        return errOPENDIR;
    }

    errorCode_t error = errSUCCESS;
    while (error == errSUCCESS) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) {
                perror(path);
                error = errREADDIR;
            }
            break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
            continue;
        }

        char child[PATH_MAX] = {0};
        error = expandPath(child, path, entry->d_name);
        if (error == errSUCCESS) {
            error = removeTree(child);
        }
    }

    if (closedir(dir) == -1) {
        perror(path);
        if (error == errSUCCESS) {
            error = errCLOSEDIR;
        }
    }
    if (error != errSUCCESS) {
        return error;
    }
    if (rmdir(path) == -1) {
        perror(path);
        return errRMDIR;
    }
    return errSUCCESS;
}

errorCode_t makeDirectory(const char *path) {
    assert(path);

    const mode_t privateDirMode = 0700;
    if (mkdir(path, privateDirMode) == -1) {
        perror(path);
        return errMKDIR;
    }
    return errSUCCESS;
}

FILE *openFile(const char *path, const char *mode) {
    assert(path);
    assert(mode);

    FILE *file = fopen(path, mode);
    if (!file) {
        perror(path);
    }
    return file;
}

errorCode_t copyStream(FILE *source, FILE *destination) {
    assert(source);
    assert(destination);

    enum { FILE_BUFFER_SIZE = 8192 };
    char buffer[FILE_BUFFER_SIZE] = {0};
    size_t size = 0;
    while ((size = fread(buffer, 1, sizeof(buffer), source)) > 0) {
        if (fwrite(buffer, 1, size, destination) != size) {
            perror("fwrite");
            return errWRITE;
        }
    }
    if (ferror(source)) {
        perror("fread");
        return errREAD;
    }
    return errSUCCESS;
}

errorCode_t closeFile(FILE *file, const char *path, errorCode_t error) {
    assert(file);
    assert(path);

    if (fclose(file) == EOF) {
        perror(path);
        if (error == errSUCCESS) {
            return errCLOSE;
        }
    }
    return error;
}

errorCode_t cpFile(const char *source, const char *destination) {
    assert(source);
    assert(destination);

    FILE *input = openFile(source, "rb");
    if (!input) {
        return errOPEN;
    }
    FILE *output = openFile(destination, "wb");
    if (!output) {
        return closeFile(input, source, errOPEN);
    }

    errorCode_t error = copyStream(input, output);
    error = closeFile(input, source, error);
    return closeFile(output, destination, error);
}

errorCode_t printFile(const char *path) {
    assert(path);

    FILE *file = openFile(path, "rb");
    if (!file) {
        return errOPEN;
    }
    errorCode_t error = copyStream(file, stdout);
    return closeFile(file, path, error);
}

errorCode_t getProcessWorkingDir(long pid, char *path) {
    assert(path);

    char link[PATH_MAX] = {0};
    snprintf(link, sizeof(link), "/proc/%ld/cwd", pid);

    char cwd[PATH_MAX] = {0};
    ssize_t length = readlink(link, cwd, sizeof(cwd));

    if (length == -1) {
        perror(link);
        return errREADLINK;
    }
    if (length == PATH_MAX) {
        fprintf(stderr, "Working directory path is too long\n");
        return errLONG_PATH;
    }

    cwd[length] = '\0';
    if (!realpath(cwd, path)) {
        perror(cwd);
        return errREALPATH;
    }
    return errSUCCESS;
}

errorCode_t saveProcessStat(long pid, const char *backupPath) {
    assert(backupPath);

    char source[PATH_MAX] = {0}, destination[PATH_MAX] = {0};
    snprintf(source, sizeof(source), "/proc/%ld/stat", pid);

    errorCode_t error = expandPath(destination, backupPath, "process.stat");
    if (error != errSUCCESS) {
        return error;
    }

    return cpFile(source, destination);
}
