#define _XOPEN_SOURCE 700

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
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
static const char *const OLD_DIR = "old";

const FileState *findFileState(const FileState *files, const char *path) {
    assert(path);

    for (const FileState *file = files; file; file = file->next) {
        if (!strcmp(file->path, path)) {
            return file;
        }
    }
    return NULL;
}

bool isFileUnchanged(const FileState *previous, const struct stat *info) {
    assert(previous);
    assert(info);

    return previous && previous->info.st_size == info->st_size &&
           previous->info.st_mtim.tv_sec == info->st_mtim.tv_sec &&
           previous->info.st_mtim.tv_nsec == info->st_mtim.tv_nsec;
}

errorCode_t rememberFile(BackupState *state, const char *path, const struct stat *info) {
    assert(state);
    assert(path);
    assert(info);

    FileState *file = calloc(1, sizeof(*file));
    if (!file) {
        perror("calloc");
        return errALLOC;
    }
    file->path = strdup(path);
    if (!file->path) {
        perror("strdup");
        free(file);
        return errALLOC;
    }
    file->info = *info;
    file->next = state->currentFiles;
    state->currentFiles = file;
    return errSUCCESS;
}

void freeFileStates(FileState *files) {
    while (files) {
        FileState *next = files->next;
        free(files->path);
        free(files);
        files = next;
    }
}

errorCode_t backupEntry(const char *source, const char *destination, BackupState *state) {
    assert(source);
    assert(destination);

    struct stat info = {0};
    if (lstat(source, &info) == -1) {
        perror(source);
        return errLSTAT;
    }
    if (S_ISDIR(info.st_mode)) {
        return backupDir(source, destination, state);
    }
    if (S_ISREG(info.st_mode)) {
        if (state) {
            errorCode_t error = rememberFile(state, source, &info);
            if (error != errSUCCESS) {
                return error;
            }
            const FileState *previous = findFileState(state->previousFiles, source);
            if (previous && isFileUnchanged(previous, &info)) {
                char previousPath[PATH_MAX] = {0};
                const char *relativePath = source + strlen(state->sourceDir);
                if (*relativePath == '/') {
                    ++relativePath;
                }
                error = expandPath(previousPath, state->previousDir, relativePath);
                if (error != errSUCCESS) {
                    return error;
                }
                if (link(previousPath, destination) == -1) {
                    perror(destination);
                    return errLINK;
                }
                return errSUCCESS;
            }
        }
        return cpFile(source, destination);
    }
    return errSUCCESS;
}

errorCode_t backupDir(const char *source, const char *destination, BackupState *state) {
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

        char from[PATH_MAX] = {0}, to[PATH_MAX] = {0};
        error = expandPath(from, source, name);
        if (error == errSUCCESS) {
            error = expandPath(to, destination, name);
        }
        if (error == errSUCCESS) {
            error = backupEntry(from, to, state);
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

errorCode_t backupSubdir(const char *srcDir, const char *backupPath,
                         const char *subDirName, BackupState *state) {
    assert(srcDir);
    assert(backupPath);
    assert(subDirName);

    char backupSubdirPath[PATH_MAX] = {0};
    errorCode_t error = expandPath(backupSubdirPath, backupPath, subDirName);
    if (error != errSUCCESS) {
        return error;
    }
    return backupDir(srcDir, backupSubdirPath, state);
}

errorCode_t backupPrevious(const char *backupPath) {
    assert(backupPath);

    char initial[PATH_MAX] = {0};
    errorCode_t error = expandPath(initial, backupPath, INITIAL_DIR);
    if (error != errSUCCESS) {
        return error;
    }

    return backupSubdir(initial, backupPath, PREVIOUS_DIR, NULL);
}

errorCode_t makeSamplesDir (const char *backupPath) {
    assert(backupPath);

    char samplesPath[PATH_MAX] = {0};
    errorCode_t error = expandPath(samplesPath, backupPath, SAMPLES_DIR);
    if (error != errSUCCESS) {
        return error;
    }

    return makeDirectory(samplesPath);
}

errorCode_t initBackup(const char *srcDir, const char *backupPath, char *absBackupPath,
                       FileState **files) {
    assert(srcDir);
    assert(backupPath);
    assert(absBackupPath);
    assert(files);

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

    BackupState state = {.sourceDir = srcDir};
    error = backupSubdir(srcDir, absBackupPath, INITIAL_DIR, &state);
    if (error == errSUCCESS) {
        error = backupPrevious(absBackupPath);
    }
    if (error != errSUCCESS) {
        freeFileStates(state.currentFiles);
        return error;
    }
    *files = state.currentFiles;
    return errSUCCESS;
}

errorCode_t samplePath(char *path, const char *backupPath, unsigned long sampleNum,
                              const char *extension) {
    assert(path);
    assert(backupPath);
    assert(extension);

    const int sampleNumberWidth = 6;
    int length = snprintf(path, PATH_MAX, "%s/%s/%0*lu.%s",
                          backupPath, SAMPLES_DIR, sampleNumberWidth, sampleNum, extension);
    if (length < 0 || length >= PATH_MAX) {
        fprintf(stderr, "Sample path is too long: %s\n", backupPath);
        return errLONG_PATH;
    }
    return errSUCCESS;
}

errorCode_t saveDiff(const char *backupPath, const char *path) {
    assert(backupPath);
    assert(path);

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
        if (chdir(backupPath) == -1) {
            perror(backupPath);
            _exit(CHILD_EXEC_FAILED);
        }
        execlp("diff", "diff", "-ruN", "--",
               PREVIOUS_DIR, NEXT_DIR, (char *)NULL);
        perror("diff");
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
    int status = 0;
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
        if (exitCode <= 1) {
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

errorCode_t saveTime(const char *path) {
    assert(path);

    struct timespec now = {0};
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

errorCode_t replacePrevious(const char *previous, const char *next, const char *old) {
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

errorCode_t saveSample(const char *srcDir, const char *backupPath, unsigned long sampleNum,
                       FileState **files) {
    assert(srcDir);
    assert(backupPath);
    assert(files);

    char previous[PATH_MAX] = {0}, next[PATH_MAX] = {0}, old[PATH_MAX] = {0};
    char diff[PATH_MAX] = {0}, time[PATH_MAX] = {0};

    if (expandPath(previous, backupPath, PREVIOUS_DIR) != errSUCCESS ||
        expandPath(next, backupPath, NEXT_DIR) != errSUCCESS ||
        expandPath(old, backupPath, OLD_DIR) != errSUCCESS ||
        samplePath(diff, backupPath, sampleNum, "diff") != errSUCCESS ||
        samplePath(time, backupPath, sampleNum, "time") != errSUCCESS) {
        return errLONG_PATH;
    }

    BackupState state = {
        .previousFiles = *files,
        .sourceDir = srcDir,
        .previousDir = previous,
    };
    errorCode_t error = backupDir(srcDir, next, &state);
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
        freeFileStates(state.currentFiles);
        unlink(diff);
        unlink(time);
        if (removeTree(next) != errSUCCESS) {
            fprintf(stderr, "Cannot remove temporary directory: %s\n", next);
        }
        return error;
    }

    freeFileStates(*files);
    *files = state.currentFiles;
    return removeTree(old);
}

errorCode_t applyPatch(const char *directory, const char *patchPath) {
    assert(directory);
    assert(patchPath);

    struct stat info = {0};
    if (lstat(patchPath, &info) == -1) {
        perror(patchPath);
        return errLSTAT;
    }
    if (info.st_size == 0) {
        return errSUCCESS;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return errFORK;
    }
    if (pid == 0) {
        execlp("patch", "patch", "--batch", "--forward", "-p1",
               "-d", directory, "-i", patchPath, (char *)NULL);
        perror("patch");
        _exit(CHILD_EXEC_FAILED);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return errWAITPID;
        }
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        return errSUCCESS;
    }
    fprintf(stderr, "Cannot apply patch: %s\n", patchPath);
    return errPATCH;
}

errorCode_t restoreBackup(const char *backupPath, unsigned long number,
                          const char *destination) {
    assert(backupPath);
    assert(destination);

    char initial[PATH_MAX] = {0}, restored[PATH_MAX] = {0};
    errorCode_t error = expandPath(initial, backupPath, INITIAL_DIR);
    if (error != errSUCCESS) {
        return error;
    }
    error = makeDirectory(destination);
    if (error != errSUCCESS) {
        return error;
    }
    if (!realpath(destination, restored)) {
        perror(destination);
        rmdir(destination);
        return errREALPATH;
    }
    if (rmdir(restored) == -1) {
        perror(restored);
        return errRMDIR;
    }
    if (directoryContains(backupPath, restored) || directoryContains(restored, backupPath)) {
        fprintf(stderr, "Restore directory must be outside the backup\n");
        return errBACKUP_LOCATION;
    }

    error = backupDir(initial, restored, NULL);
    for (unsigned long sample = 1; error == errSUCCESS && sample <= number; ++sample) {
        char patchPath[PATH_MAX] = {0};
        error = samplePath(patchPath, backupPath, sample, "diff");
        if (error == errSUCCESS) {
            error = applyPatch(restored, patchPath);
        }
    }
    if (error != errSUCCESS) {
        if (removeTree(restored) != errSUCCESS) {
            fprintf(stderr, "Cannot remove incomplete restore: %s\n", restored);
        }
    }
    return error;
}

errorCode_t printSample(const char *backupPath, unsigned long sampleNum) {
    assert(backupPath);

    char time[PATH_MAX] = {0}, diff[PATH_MAX] = {0};
    if (samplePath(time, backupPath, sampleNum, "time") != errSUCCESS ||
        samplePath(diff, backupPath, sampleNum, "diff") != errSUCCESS) {
        return errLONG_PATH;
    }

    if (printf("Sample %lu, Unix time ", sampleNum) < 0) {
        perror("stdout");
        return errWRITE;
    }
    errorCode_t error = printFile(time);
    if (error != errSUCCESS) {
        return error;
    }
    return printFile(diff);
}
