#define _POSIX_C_SOURCE 200809L

#include "snapshot/snapshot_capture.h"
#include "files/file_processing.h"
#include "files/file_scan.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static bool copy_text_entry(int directory_fd,
                            const char* name,
                            void* context) {
    enum file_kind kind = classify_file(directory_fd, name);
    if (kind != FILE_KIND_TEXT)
        return kind == FILE_KIND_BINARY;

    const int* snapshot_fd = context;
    return copy_regular_file(directory_fd, *snapshot_fd, name);
}

static bool process_is_current(long pid,
                               uintmax_t expected_start_time) {
    uintmax_t start_time;
    if (!read_process_start_time(pid, &start_time))
        return false;
    if (start_time != expected_start_time) {
        fprintf(stderr, "The process using PID %ld has changed\n", pid);
        return false;
    }
    return true;
}

bool capture_snapshot(long pid,
                      uintmax_t expected_start_time,
                      const char* path) {
    if (!process_is_current(pid, expected_start_time))
        return false;

    char* cwd = read_process_cwd(pid);
    if (cwd == NULL)
        return false;

    bool success = false;
    if (mkdir(path, 0700) == -1) {
        perror(path);
    } else {
        int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd == -1) {
            perror(path);
        } else {
            success = visit_regular_files(cwd, copy_text_entry, &fd);
            if (close(fd) == -1) {
                perror(path);
                success = false;
            }
        }
    }

    free(cwd);
    return success && process_is_current(pid, expected_start_time);
}
