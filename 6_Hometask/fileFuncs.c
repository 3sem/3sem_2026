#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <sys/wait.h>
#include <limits.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>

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

errorCode_t createDiff(const char *oldPath,
                       const char *newPath,
                       const char *diffPath) {
    assert(oldPath);
    assert(newPath);
    assert(diffPath);

    int fd = open(diffPath, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd == -1) {
        perror(diffPath);
        return errOPEN;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        if (close(fd) == -1) {
            perror("close diff file");
        }
        return errFORK;
    }

    if (pid == 0) {
        if (dup2(fd, STDOUT_FILENO) == -1) {
            perror("dup2");
            _exit(126);
        }
        if (fd != STDOUT_FILENO && close(fd) == -1) {
            perror("close diff file");
            _exit(125);
        }
        execlp("diff", "diff", "-u", "--", oldPath, newPath, (char *)NULL);
        perror("execlp diff");
        _exit(127);
    }

    errorCode_t result = errSUCCESS;
    if (close(fd) == -1) {
        perror("close diff file");
        result = errCLOSE;
    }

    int status;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno == EINTR) {
            continue;
        }
        perror("waitpid");
        return result == errSUCCESS ? errWAITPID : result;
    }

    errorCode_t childError = errSUCCESS;
    if (!WIFEXITED(status)) {
        fprintf(stderr, "diff terminated by a signal\n");
        childError = errDIFF;
    } else {
        int exitCode = WEXITSTATUS(status);
        if (exitCode == 125) {
            childError = errCLOSE;
        } else if (exitCode == 126) {
            childError = errDUP2;
        } else if (exitCode == 127) {
            childError = errEXEC;
        } else if (exitCode > 1) {
            fprintf(stderr, "diff failed with exit code %d\n", exitCode);
            childError = errDIFF;
        }
    }
    return result == errSUCCESS ? childError : result;
}

errorCode_t applyDiff(const char *filePath, const char *diffPath) {
    assert(filePath);
    assert(diffPath);

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return errFORK;
    }

    if (pid == 0) {
        execlp("patch", "patch", "--batch", "--forward",
               "-i", diffPath, "--", filePath, (char *)NULL);
        perror("execlp patch");
        _exit(127);
    }

    int status;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno == EINTR) {
            continue;
        }
        perror("waitpid");
        return errWAITPID;
    }

    if (!WIFEXITED(status)) {
        fprintf(stderr, "patch terminated by a signal\n");
        return errPATCH;
    }

    int exitCode = WEXITSTATUS(status);
    if (exitCode == 127) {
        return errEXEC;
    }
    if (exitCode != 0) {
        fprintf(stderr, "patch failed with exit code %d\n", exitCode);
        return errPATCH;
    }
    return errSUCCESS;
}
