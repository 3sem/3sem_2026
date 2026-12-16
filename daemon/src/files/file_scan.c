#define _POSIX_C_SOURCE 200809L

#include "files/file_scan.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

char* read_process_cwd(long pid) {
    char path[100];
    int path_length = snprintf(path, sizeof(path), "/proc/%ld/cwd", pid);
    if (path_length < 0 || (size_t)path_length >= sizeof(path)) {
        fprintf(stderr, "Could not format the procfs path for PID %ld\n", pid);
        return NULL;
    }

    const size_t initial_cwd_capacity = 100;
    size_t capacity = initial_cwd_capacity;
    char* cwd = NULL;
    ssize_t length;
    while (true) {
        char* buffer = realloc(cwd, capacity);
        if (buffer == NULL) {
            perror("Could not allocate a path buffer");
            free(cwd);
            return NULL;
        }
        cwd = buffer;

        /* Leave room for the string terminator. */
        length = readlink(path, cwd, capacity - 1);
        if (length < 0) {
            perror(path);
            free(cwd);
            return NULL;
        }
        if ((size_t)length < capacity - 1)
            break;
        if (capacity > (size_t)SSIZE_MAX / 2) {
            fprintf(stderr, "Working directory path is too long: %s\n", path);
            free(cwd);
            return NULL;
        }
        capacity *= 2;
    }

    cwd[length] = '\0';
    return cwd;
}

static bool parse_process_start_time(const char* record,
                                     uintmax_t* start_time) {
    /* comm can contain spaces, newlines and parentheses. */
    const char* comm_end = strrchr(record, ')');
    if (comm_end == NULL || comm_end[1] != ' ')
        return false;

    const char* field = comm_end + 1;
    for (int number = 3; number < 22; ++number) {
        field += strspn(field, " \t");
        size_t length = strcspn(field, " \t\n");
        if (length == 0)
            return false;
        field += length;
    }

    field += strspn(field, " \t");
    if (*field < '0' || *field > '9')
        return false;
    char* end;
    errno = 0;
    uintmax_t value = strtoumax(field, &end, 10);
    if (errno == ERANGE || *end != ' ')
        return false;

    *start_time = value;
    return true;
}

bool read_process_start_time(long pid,
                             uintmax_t* start_time) {
    char path[100];
    int path_length = snprintf(path, sizeof(path), "/proc/%ld/stat", pid);
    if (path_length < 0 || (size_t)path_length >= sizeof(path)) {
        fprintf(stderr, "Could not format the procfs stat path for PID %ld\n", pid);
        return false;
    }

    FILE* stat_file = fopen(path, "r");
    if (stat_file == NULL) {
        perror(path);
        return false;
    }

    char record[4096];
    size_t count = fread(record, 1, sizeof(record) - 1, stat_file);
    bool success = !ferror(stat_file);
    if (!success)
        perror(path);
    if (fclose(stat_file) == EOF) {
        perror(path);
        success = false;
    }
    if (!success)
        return false;

    record[count] = '\0';
    if (count == sizeof(record) - 1 || !parse_process_start_time(record, start_time)) {
        fprintf(stderr, "Could not read the process start time from %s\n", path);
        return false;
    }
    return true;
}

bool visit_regular_files(const char* cwd,
                         bool (*visit)(int directory_fd,
                                       const char* name,
                                       void* context),
                         void* context) {
    DIR* directory = opendir(cwd);
    if (directory == NULL) {
        perror("Could not open the working directory");
        return false;
    }

    bool success = true;
    int directory_fd = dirfd(directory);
    if (directory_fd == -1) {
        perror("Could not get the working directory descriptor");
        success = false;
    } else {
        while (true) {
            errno = 0;
            struct dirent* entry = readdir(directory);
            if (entry == NULL) {
                if (errno != 0) {
                    perror("Could not read the working directory");
                    success = false;
                }
                break;
            }

            struct stat info;
            if (fstatat(directory_fd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
                if (errno == ENOENT)
                    continue;

                perror(entry->d_name);
                success = false;
                break;
            }
            if (!S_ISREG(info.st_mode))
                continue;

            if (!visit(directory_fd, entry->d_name, context)) {
                success = false;
                break;
            }
        }
    }

    if (closedir(directory) == -1) {
        perror("Could not close the working directory");
        success = false;
    }
    return success;
}
