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

int cpFile(const char* srcFilePath, const char* dstFilePath) {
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

int printfFileList (struct stat *fileInfo, char* filePath) {
    if (S_ISDIR(fileInfo->st_mode)) {
        printf("directory: %s/\n", filePath);
        if (listRegularFiles(filePath) != 0) {
            return 1;
        }
    } else if (S_ISREG(fileInfo->st_mode)) {
            printf("text file: %s\n", filePath);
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
