#define _POSIX_C_SOURCE 200809L

#include "monitor/daemonize.h"
#include "files/file_processing.h"
#include "files/file_scan.h"
#include "monitor/monitor.h"
#include "monitor/monitor_control.h"
#include "monitor/monitor_timer.h"
#include "snapshot/snapshot_diff.h"
#include "snapshot/snapshot_restore.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool parse_positive_int(const char* argument,
                               long* number) {
    char* end;
    errno = 0;
    long value = strtol(argument, &end, 10);
    if (argument[0] < '0' || argument[0] > '9' || *end != '\0' || errno == ERANGE || value <= 0 || value > INT_MAX)
        return false;

    *number = value;
    return true;
}

static int run_monitor_command(const char* program,
                               int argument_count,
                               char* const arguments[],
                               bool detached) {
    if (argument_count != 3 && argument_count != 4) {
        fprintf(stderr, "Usage: %s [-i|-d] PID HISTORY_DIR PERIOD_MS [MAX_SNAPSHOTS]\n", program);
        return EXIT_FAILURE;
    }

    long pid;
    long period_ms;
    long max_snapshots = 100;
    if (!parse_positive_int(arguments[0], &pid)) {
        fprintf(stderr, "Invalid PID: %s\n", arguments[0]);
        return EXIT_FAILURE;
    }
    if (!parse_positive_int(arguments[2], &period_ms)) {
        fprintf(stderr, "Invalid period in milliseconds: %s\n", arguments[2]);
        return EXIT_FAILURE;
    }
    if (argument_count == 4 && !parse_positive_int(arguments[3], &max_snapshots)) {
        fprintf(stderr, "Invalid snapshot limit: %s\n", arguments[3]);
        return EXIT_FAILURE;
    }

    bool success = detached ? start_monitor_daemon(pid, arguments[1], period_ms, max_snapshots)
                            : run_monitor(pid, arguments[1], period_ms, max_snapshots);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}

static bool process_text_file(int directory_fd,
                              const char* name,
                              void* context) {
    enum file_kind kind = classify_file(directory_fd, name);
    if (kind == FILE_KIND_ERROR)
        return false;
    if (kind == FILE_KIND_BINARY)
        return true;

    int snapshot_fd = *(int*)context;
    if (snapshot_fd != -1 && !copy_regular_file(directory_fd, snapshot_fd, name))
        return false;

    if (printf("%s\n", name) < 0) {
        perror("Could not write a directory entry");
        return false;
    }
    return true;
}

int main(int argc,
         char* argv[]) {
    if (argc > 1 && strcmp(argv[1], "--control") == 0) {
        if (argc < 4 || argc > 5) {
            fprintf(stderr, "Usage: %s --control HISTORY_DIR COMMAND [VALUE]\n", argv[0]);
            return EXIT_FAILURE;
        }
        return send_monitor_command(argv[2], argc - 3, argv + 3) ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    if (argc > 1 && (strcmp(argv[1], "-i") == 0 || strcmp(argv[1], "-d") == 0))
        return run_monitor_command(argv[0], argc - 2, argv + 2, strcmp(argv[1], "-d") == 0);

    if (argc > 1 && strcmp(argv[1], "--restore") == 0) {
        if (argc < 5) {
            fprintf(stderr, "Usage: %s --restore BASE_DIR OUTPUT_DIR SAMPLE_DIR...\n", argv[0]);
            return EXIT_FAILURE;
        }
        return restore_snapshot(argv[2], argv[3], argc - 4, argv + 4) ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    if (argc > 1 && strcmp(argv[1], "--save-sample") == 0) {
        if (argc != 5) {
            fprintf(stderr, "Usage: %s --save-sample OLD_DIR NEW_DIR SAMPLE_DIR\n", argv[0]);
            return SNAPSHOT_DIFF_ERROR;
        }
        return save_snapshot_sample(argv[2], argv[3], argv[4]) ? EXIT_SUCCESS : SNAPSHOT_DIFF_ERROR;
    }

    if (argc > 1 && strcmp(argv[1], "--diff-snapshots") == 0) {
        if (argc != 4) {
            fprintf(stderr, "Usage: %s --diff-snapshots OLD_DIR NEW_DIR\n", argv[0]);
            return SNAPSHOT_DIFF_ERROR;
        }
        return compare_snapshots(argv[2], argv[3]);
    }

    if (argc > 1 && strcmp(argv[1], "--diff") == 0) {
        if (argc != 4) {
            fprintf(stderr, "Usage: %s --diff OLD_FILE NEW_FILE\n", argv[0]);
            return SNAPSHOT_DIFF_ERROR;
        }
        return compare_snapshot_files(argv[2], argv[3]);
    }

    if (argc == 4 || argc == 5)
        return run_monitor_command(argv[0], argc - 1, argv + 1, false);

    if (argc != 2 && argc != 3) {
        fprintf(stderr, "Usage: %s PID [SNAPSHOT_DIR]\n", argv[0]);
        return EXIT_FAILURE;
    }

    long pid;
    if (!parse_positive_int(argv[1], &pid)) {
        fprintf(stderr, "Invalid PID: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    char* cwd = read_process_cwd(pid);
    if (cwd == NULL)
        return EXIT_FAILURE;

    if (puts(cwd) == EOF || fflush(stdout) == EOF) {
        perror("Could not write the working directory");
        free(cwd);
        return EXIT_FAILURE;
    }

    int snapshot_fd = -1;
    if (argc == 3) {
        snapshot_fd = open(argv[2], O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (snapshot_fd == -1) {
            perror(argv[2]);
            free(cwd);
            return EXIT_FAILURE;
        }
    }

    bool success = visit_regular_files(cwd, process_text_file, &snapshot_fd);
    if (snapshot_fd != -1 && close(snapshot_fd) == -1) {
        perror("Could not close the snapshot directory");
        success = false;
    }
    if (success && fflush(stdout) == EOF) {
        perror("Could not write the directory entries");
        success = false;
    }

    free(cwd);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
