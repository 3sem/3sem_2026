#define _XOPEN_SOURCE 700

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "backup.h"
#include "consts.h"
#include "fileFuncs.h"

static const char *const PREVIOUS_DIR = "previous";
static const char *const NEXT_DIR = "next";
static const char *const SAMPLES_DIR = "samples";
static const char *const INITIAL_DIR = "initial";

static errorCode_t backupDir(const char *source, const char *destination);

static errorCode_t backupEntry(const char *source, const char *destination) {
    assert(source);
    assert(destination);

    struct stat info;
    if (lstat(source, &info) == -1) {
        perror(source);
        return errLSTAT;
    }
    if (S_ISDIR(info.st_mode)) {
        return backupDir(source, destination);
    }
    if (S_ISREG(info.st_mode)) {
        return cpFile(source, destination);
    }
    return errSUCCESS;
}

static errorCode_t backupDir(const char *source, const char *destination) {
    assert(source);
    assert(destination);

    DIR *dir = opendir(source);
    if (!dir) {
        perror(source);
        return errOPENDIR;
    }

    errorCode_t error = makeDirectory(destination);
    while (error == errSUCCESS) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) {
                perror(source);
                error = errREADDIR;
            }
            break;
        }
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) {
            continue;
        }

        char from[PATH_MAX], to[PATH_MAX];
        error = expandPath(from, source, name);
        if (error == errSUCCESS) {
            error = expandPath(to, destination, name);
        }
        if (error == errSUCCESS) {
            error = backupEntry(from, to);
        }
    }
    if (closedir(dir) == -1) {
        perror(source);
        if (error == errSUCCESS) {
            return errCLOSEDIR;
        }
    }
    return error;
}

static errorCode_t backupSubdir(const char *srcDir, const char *backupPath,
                                const char *subDirName) {
    assert(srcDir);
    assert(backupPath);
    assert(subDirName);

    char backupSubdirPath[PATH_MAX];
    errorCode_t error = expandPath(backupSubdirPath, backupPath, subDirName);
    if (error != errSUCCESS) {
        return error;
    }
    return backupDir(srcDir, backupSubdirPath);
}

static errorCode_t backupPrevious(const char *backupPath) {
    assert(backupPath);

    char initial[PATH_MAX];
    errorCode_t error = expandPath(initial, backupPath, INITIAL_DIR);
    if (error != errSUCCESS) {
        return error;
    }

    return backupSubdir(initial, backupPath, PREVIOUS_DIR);
}

errorCode_t makeSamplesDir (const char *backupPath) {
    assert(backupPath);

    char samplesPath[PATH_MAX];
    errorCode_t error = expandPath(samplesPath, backupPath, SAMPLES_DIR);
    if (error != errSUCCESS) {
        return error;
    }

    return makeDirectory(samplesPath);
}

errorCode_t initBackup(const char *srcDir, const char *backupPath, char *absBackupPath) {
    assert(srcDir);
    assert(backupPath);
    assert(absBackupPath);

    errorCode_t error = makeDirectory(backupPath);
    if (error != errSUCCESS) {
        return error;
    }
    if (!realpath(backupPath, absBackupPath)) {
        perror(backupPath);
        rmdir(backupPath);
        return errREALPATH;
    }
    if (directoryContains(srcDir, absBackupPath)) {
        fprintf(stderr, "Backup must be outside the monitored directory\n");
        rmdir(backupPath);
        return errBACKUP_LOCATION;
    }

    error = makeSamplesDir(absBackupPath);
    if (error != errSUCCESS) {
        return error;
    }

    error = backupSubdir(srcDir, absBackupPath, INITIAL_DIR);
    if (error != errSUCCESS) {
        return error;
    }
    return backupPrevious(absBackupPath);
}

static errorCode_t samplePath(char *path, const char *backupPath, unsigned long number,
                              const char *extension) {
    assert(path);
    assert(backupPath);
    assert(extension);

    const int sampleNumberWidth = 6;
    int length = snprintf(path, PATH_MAX, "%s/%s/%0*lu.%s",
                          backupPath, SAMPLES_DIR, sampleNumberWidth, number, extension);
    if (length < 0 || length >= PATH_MAX) {
        fprintf(stderr, "Sample path is too long: %s\n", backupPath);
        return errLONG_PATH;
    }
    return errSUCCESS;
}

static int removeEntry(const char *path, const struct stat *info,
                       int type, struct FTW *position) {
    assert(path);
    assert(info);
    assert(position);

    (void)info;
    (void)type;
    (void)position;
    return remove(path);
}

static errorCode_t saveDiff(const char *backupPath, const char *path) {
    assert(backupPath);
    assert(path);

    enum {
        DIFF_CHANGED = 1,
        CHILD_DUP2_FAILED = 126,
        CHILD_EXEC_FAILED = 127,
    };

    int output = open(path, O_WRONLY | O_CREAT | O_TRUNC, PRIVATE_FILE_MODE);
    if (output == -1) {
        perror(path);
        return errOPEN;
    }

    pid_t pid = fork();
    if (pid == 0) {
        if (dup2(output, STDOUT_FILENO) == -1) {
            perror("dup2");
            _exit(CHILD_DUP2_FAILED);
        }
        if (output != STDOUT_FILENO) {
            close(output);
        }
        execlp("git", "git", "-C", backupPath, "diff", "--no-index",
               "--no-renames", "--no-color", "--binary", "--no-ext-diff",
               "--no-textconv", "--src-prefix=a/", "--dst-prefix=b/",
               "--", PREVIOUS_DIR, NEXT_DIR, (char *)NULL);
        perror("git");
        _exit(CHILD_EXEC_FAILED);
    }

    if (pid == -1) {
        perror("fork");
        close(output);
        return errFORK;
    }
    errorCode_t error = errSUCCESS;
    if (close(output) == -1) {
        perror(path);
        error = errCLOSE;
    }

    int status;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return error == errSUCCESS ? errWAITPID : error;
        }
    }
    if (error != errSUCCESS) {
        return error;
    }
    if (WIFEXITED(status)) {
        int exitCode = WEXITSTATUS(status);
        if (exitCode <= DIFF_CHANGED) {
            return errSUCCESS;
        }
        if (exitCode == CHILD_DUP2_FAILED) {
            return errDUP2;
        }
        if (exitCode == CHILD_EXEC_FAILED) {
            return errEXEC;
        }
    }
    fprintf(stderr, "Cannot create diff: %s\n", path);
    return errDIFF;
}

static errorCode_t saveTime(const char *path) {
    assert(path);

    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) == -1) {
        perror("clock_gettime");
        return errTIME;
    }

    FILE *file = fopen(path, "w");
    if (!file) {
        perror(path);
        return errOPEN;
    }
    if (fprintf(file, "%lld.%03ld\n", (long long)now.tv_sec,
                now.tv_nsec / NS_PER_MILLISECOND) < 0) {
        perror(path);
        fclose(file);
        return errWRITE;
    }
    if (fclose(file) == EOF) {
        perror(path);
        return errCLOSE;
    }
    return errSUCCESS;
}

static errorCode_t replacePrevious(const char *previous, const char *next, const char *old) {
    assert(previous);
    assert(next);
    assert(old);

    if (rename(previous, old) == -1) {
        perror(previous);
        return errRENAME;
    }
    if (rename(next, previous) == -1) {
        perror(next);
        if (rename(old, previous) == -1) {
            perror(old);
        }
        return errRENAME;
    }
    return errSUCCESS;
}

errorCode_t saveSample(const char *srcDir, const char *backupPath, unsigned long number) {
    assert(srcDir);
    assert(backupPath);

    const int removeTreeFdLimit = 16;
    char previous[PATH_MAX], next[PATH_MAX], old[PATH_MAX];
    char diff[PATH_MAX], time[PATH_MAX];
    if (expandPath(previous, backupPath, PREVIOUS_DIR) != errSUCCESS ||
        expandPath(next, backupPath, NEXT_DIR) != errSUCCESS ||
        expandPath(old, backupPath, "old") != errSUCCESS ||
        samplePath(diff, backupPath, number, "diff") != errSUCCESS ||
        samplePath(time, backupPath, number, "time") != errSUCCESS) {
        return errLONG_PATH;
    }

    errorCode_t error = backupDir(srcDir, next);
    if (error == errSUCCESS) {
        error = saveDiff(backupPath, diff);
    }
    if (error == errSUCCESS) {
        error = saveTime(time);
    }
    if (error == errSUCCESS) {
        error = replacePrevious(previous, next, old);
    }
    if (error != errSUCCESS) {
        unlink(diff);
        unlink(time);
        nftw(next, removeEntry, removeTreeFdLimit, FTW_DEPTH | FTW_PHYS);
        return error;
    }

    if (nftw(old, removeEntry, removeTreeFdLimit, FTW_DEPTH | FTW_PHYS) == -1) {
        perror(old);
        return errUNLINK;
    }
    return errSUCCESS;
}

errorCode_t printSample(const char *backupPath, unsigned long number) {
    assert(backupPath);

    char time[PATH_MAX], diff[PATH_MAX];
    if (samplePath(time, backupPath, number, "time") != errSUCCESS ||
        samplePath(diff, backupPath, number, "diff") != errSUCCESS) {
        return errLONG_PATH;
    }

    if (printf("Sample %lu, Unix time ", number) < 0) {
        perror("stdout");
        return errWRITE;
    }
    errorCode_t error = printFile(time);
    if (error != errSUCCESS) {
        return error;
    }
    return printFile(diff);
}
