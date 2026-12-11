#define _GNU_SOURCE

#include "files/file_tree.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

char* join_path(const char* directory,
                const char* name) {
    char* path;
    if (asprintf(&path, "%s/%s", directory, name) < 0) {
        perror("Could not allocate a monitor path");
        return NULL;
    }
    return path;
}

char* numbered_path(const char* directory,
                    const char* prefix,
                    uintmax_t number) {
    char* path;
    if (asprintf(&path, "%s/%s-%ju", directory, prefix, number) < 0) {
        perror("Could not allocate a numbered monitor path");
        return NULL;
    }
    return path;
}

bool remove_file_tree(int parent_fd,
                      const char* name) {
    struct stat info;
    if (fstatat(parent_fd, name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
        if (errno == ENOENT)
            return true;
        perror(name);
        return false;
    }
    if (!S_ISDIR(info.st_mode)) {
        if (unlinkat(parent_fd, name, 0) == 0)
            return true;
        perror(name);
        return false;
    }

    int fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1) {
        perror(name);
        return false;
    }
    DIR* directory = fdopendir(fd);
    if (directory == NULL) {
        perror(name);
        close(fd);
        return false;
    }

    bool success = true;
    while (true) {
        errno = 0;
        struct dirent* entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) {
                perror(name);
                success = false;
            }
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        if (!remove_file_tree(fd, entry->d_name))
            success = false;
    }
    if (closedir(directory) == -1) {
        perror(name);
        success = false;
    }
    if (success && unlinkat(parent_fd, name, AT_REMOVEDIR) == -1) {
        perror(name);
        success = false;
    }
    return success;
}
