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

int getProcessWorkingDir(long pid, char *cwd, size_t cwdSize) {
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

static void runFileUtility(const char *path, int pipefd[2]) {
    close(pipefd[0]);
    if (dup2(pipefd[1], STDOUT_FILENO) == -1) {
        perror("dup2");
        _exit(127);
    }
    if (pipefd[1] != STDOUT_FILENO) {
        close(pipefd[1]);
    }
    execlp("file", "file", "-E", "--mime-type", "-b", "--",
           path, (char *)NULL);
    perror("execlp file");
    _exit(127);
}

static int waitForProcess(pid_t pid) {
    int status;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int getFileMimeType(const char *path, char *mimeType, int bufferSize) {
    int pipefd[2];
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return -1;
    }

    FILE *output = fdopen(pipefd[0], "r");
    if (output == NULL) {
        perror("fdopen");
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        fclose(output);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        runFileUtility(path, pipefd);
    }

    close(pipefd[1]);
    int result = -1;
    if (fgets(mimeType, bufferSize, output) != NULL && strchr(mimeType, '\n')) {
        result = 0;
    }
    fclose(output);

    if (waitForProcess(pid) != 0 || result == -1) {
        fprintf(stderr, "Cannot determine file type: %s\n", path);
        return -1;
    }
    return 0;
}

int isTextFile(const char *path) {
    char mimeType[256];
    if (getFileMimeType(path, mimeType, sizeof(mimeType)) != 0) {
        return -1;
    }
    return strncmp(mimeType, "text/", 5) == 0;
}

int listRegularFiles(const char *dirPath);

int printfFileList (struct stat *fileInfo, char* filePath) {
    if (S_ISDIR(fileInfo->st_mode)) {
        printf("directory: %s/\n", filePath);
        if (listRegularFiles(filePath) != 0) {
            return 1;
        }
    } else if (S_ISREG(fileInfo->st_mode)) {
        int text = isTextFile(filePath);
        if (text == -1) {
            return 1;
        } else if (text == 1) {
            printf("text file: %s\n", filePath);
        }
    }

    return 0;
}

int listRegularFiles(const char *dirPath) {
    DIR *dir = opendir(dirPath);
    if (!dir) {
        perror(dirPath);
        return 1;
    }

    int result = 0;
    char fullpath[PATH_MAX];
    struct stat info;

    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (entry == NULL) {
            if (errno != 0) {
                perror("readdir");
                result = 1;
            }
            break;
        }

        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
            continue;
        }

        int n = snprintf(fullpath, sizeof(fullpath), "%s/%s",
                         dirPath, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(fullpath)) {
            fprintf(stderr, "path too long: %s/%s\n", dirPath, entry->d_name);
            result = 1;
            continue;
        }

        if (lstat(fullpath, &info) == -1) {
            perror(fullpath);
            result = 1;
            continue;
        }

        if (printfFileList(&info, fullpath) != 0) {
            result = 1;
        }
    }

    if (closedir(dir) == -1) {
        perror("closedir");
        result = 1;
    }
    return result;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <PID>\n", argv[0]);
        return 1;
    }

    char *endptr = NULL;
    errno = 0;
    long pid = strtol(argv[1], &endptr, 10);
    if (errno == ERANGE || endptr == argv[1] || *endptr != '\0' ||
        pid <= 0 || pid > INT_MAX) {
        fprintf(stderr, "Invalid PID: %s\n", argv[1]);
        return 1;
    }

    char cwd[PATH_MAX];
    if (getProcessWorkingDir(pid, cwd, sizeof(cwd)) != 0) {
        return 1;
    }

    if (listRegularFiles(cwd) != 0) {
        return 1;
    }
    return 0;
}
