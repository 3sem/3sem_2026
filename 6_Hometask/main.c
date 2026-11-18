#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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

        if (S_ISDIR(info.st_mode)) {
            printf("directory: %s/\n", fullpath);
            if (listRegularFiles(fullpath) != 0) {
                result = 1;
            }
        } else if (S_ISREG(info.st_mode)) {
            printf("regular file: %s\n", fullpath);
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
