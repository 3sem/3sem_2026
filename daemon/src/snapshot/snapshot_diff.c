#define _POSIX_C_SOURCE 200809L

#include "snapshot/snapshot_diff.h"
#include "files/file_processing.h"
#include "files/file_scan.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static enum snapshot_diff_result compare_files_to_fd(const char* old_path,
                                                     const char* new_path,
                                                     int output_fd) {
    /* diff treats a lone dash as standard input even after --. */
    const char* old_operand = strcmp(old_path, "-") == 0 ? "./-" : old_path;
    const char* new_operand = strcmp(new_path, "-") == 0 ? "./-" : new_path;

    pid_t child = fork();
    if (child == -1) {
        perror("Could not start diff");
        return SNAPSHOT_DIFF_ERROR;
    }
    if (child == 0) {
        if (output_fd == STDOUT_FILENO) {
            execlp("diff", "diff", "-u", "--", old_operand, new_operand, (char*)NULL);
        } else {
            if (dup2(output_fd, STDOUT_FILENO) == -1)
                _exit(126);

            /* Keep a patch even when a text encoding contains NUL bytes. */
            execlp("diff", "diff", "-a", "-u", "--", old_operand, new_operand, (char*)NULL);
        }
        _exit(127);
    }

    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        perror("Could not wait for diff");
        return SNAPSHOT_DIFF_ERROR;
    }
    if (WIFSIGNALED(status)) {
        fprintf(stderr, "diff terminated by signal %d\n", WTERMSIG(status));
        return SNAPSHOT_DIFF_ERROR;
    }
    if (!WIFEXITED(status))
        return SNAPSHOT_DIFF_ERROR;

    switch (WEXITSTATUS(status)) {
    case SNAPSHOT_DIFF_EQUAL:
        return SNAPSHOT_DIFF_EQUAL;
    case SNAPSHOT_DIFF_CHANGED:
        return SNAPSHOT_DIFF_CHANGED;
    case SNAPSHOT_DIFF_ERROR:
        return SNAPSHOT_DIFF_ERROR;
    case 127:
        fprintf(stderr, "Could not execute diff\n");
        return SNAPSHOT_DIFF_ERROR;
    default:
        fprintf(stderr, "diff exited with status %d\n", WEXITSTATUS(status));
        return SNAPSHOT_DIFF_ERROR;
    }
}

enum snapshot_diff_result compare_snapshot_files(const char* old_path,
                                                 const char* new_path) {
    return compare_files_to_fd(old_path, new_path, STDOUT_FILENO);
}

enum file_presence {
    FILE_ABSENT,
    FILE_PRESENT,
    FILE_STAT_ERROR,
};

struct sample_output {
    FILE* operations;
    int created_fd;
    int patches_fd;
};

struct snapshot_comparison {
    const char* old_directory;
    const char* new_directory;
    int old_directory_fd;
    int new_directory_fd;
    struct sample_output* sample;
    bool changed;
};

static enum file_presence find_regular_file(int directory_fd,
                                            const char* name) {
    struct stat info;
    if (fstatat(directory_fd, name, &info, AT_SYMLINK_NOFOLLOW) == 0)
        return S_ISREG(info.st_mode) ? FILE_PRESENT : FILE_ABSENT;
    if (errno == ENOENT)
        return FILE_ABSENT;

    perror(name);
    return FILE_STAT_ERROR;
}

static char* snapshot_file_path(const char* directory,
                                const char* name) {
    int length = snprintf(NULL, 0, "%s/%s", directory, name);
    if (length < 0) {
        perror("Could not format the snapshot file path");
        return NULL;
    }

    size_t capacity = (size_t)length + 1;
    char* path = malloc(capacity);
    if (path == NULL) {
        perror("Could not allocate the snapshot file path");
        return NULL;
    }
    int written = snprintf(path, capacity, "%s/%s", directory, name);
    if (written != length) {
        fprintf(stderr, "Could not format the snapshot file path: %s/%s\n", directory, name);
        free(path);
        return NULL;
    }
    return path;
}

static bool write_operation(FILE* operations,
                            const char* operation,
                            const char* name) {
    size_t operation_size = strlen(operation) + 1;
    size_t name_size = strlen(name) + 1;
    if (fwrite(operation, 1, operation_size, operations) != operation_size ||
        fwrite(name, 1, name_size, operations) != name_size) {
        perror("Could not write the sample operations");
        return false;
    }
    return true;
}

static bool report_path_change(struct snapshot_comparison* comparison,
                               const char* operation,
                               const char* name) {
    if (comparison->sample != NULL) {
        if (!write_operation(comparison->sample->operations, operation, name))
            return false;
    } else if (printf("%s %s\n", operation, name) < 0) {
        perror("Could not write the snapshot comparison");
        return false;
    }
    comparison->changed = true;
    return true;
}

static enum snapshot_diff_result save_patch(int patches_fd,
                                            const char* name,
                                            const char* old_path,
                                            const char* new_path) {
    int patch_fd = openat(patches_fd, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (patch_fd == -1) {
        perror(name);
        return SNAPSHOT_DIFF_ERROR;
    }

    enum snapshot_diff_result result = compare_files_to_fd(old_path, new_path, patch_fd);
    if (close(patch_fd) == -1) {
        perror(name);
        result = SNAPSHOT_DIFF_ERROR;
    }
    if (result != SNAPSHOT_DIFF_CHANGED && unlinkat(patches_fd, name, 0) == -1) {
        perror(name);
        return SNAPSHOT_DIFF_ERROR;
    }
    return result;
}

static bool compare_old_entry(int directory_fd,
                              const char* name,
                              void* context) {
    (void)directory_fd;
    struct snapshot_comparison* comparison = context;
    enum file_presence presence = find_regular_file(comparison->new_directory_fd, name);
    if (presence == FILE_STAT_ERROR)
        return false;
    if (presence == FILE_ABSENT)
        return report_path_change(comparison, "DELETE", name);

    if (comparison->sample == NULL && fflush(stdout) == EOF) {
        perror("Could not write the snapshot comparison");
        return false;
    }

    char* old_path = snapshot_file_path(comparison->old_directory, name);
    if (old_path == NULL)
        return false;
    char* new_path = snapshot_file_path(comparison->new_directory, name);
    if (new_path == NULL) {
        free(old_path);
        return false;
    }

    enum snapshot_diff_result result;
    if (comparison->sample == NULL)
        result = compare_snapshot_files(old_path, new_path);
    else
        result = save_patch(comparison->sample->patches_fd, name, old_path, new_path);
    free(new_path);
    free(old_path);

    if (result == SNAPSHOT_DIFF_CHANGED) {
        if (comparison->sample != NULL)
            return report_path_change(comparison, "MODIFY", name);
        comparison->changed = true;
    }
    return result != SNAPSHOT_DIFF_ERROR;
}

static bool compare_new_entry(int directory_fd,
                              const char* name,
                              void* context) {
    struct snapshot_comparison* comparison = context;
    enum file_presence presence = find_regular_file(comparison->old_directory_fd, name);
    if (presence == FILE_STAT_ERROR)
        return false;
    if (presence == FILE_PRESENT)
        return true;

    if (comparison->sample != NULL && !copy_regular_file(directory_fd, comparison->sample->created_fd, name))
        return false;
    return report_path_change(comparison, "CREATE", name);
}

static enum snapshot_diff_result compare_snapshot_directories(const char* old_directory,
                                                              const char* new_directory,
                                                              struct sample_output* sample) {
    int old_directory_fd = open(old_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (old_directory_fd == -1) {
        perror(old_directory);
        return SNAPSHOT_DIFF_ERROR;
    }
    int new_directory_fd = open(new_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (new_directory_fd == -1) {
        perror(new_directory);
        close(old_directory_fd);
        return SNAPSHOT_DIFF_ERROR;
    }

    struct snapshot_comparison comparison = {
        .old_directory = old_directory,
        .new_directory = new_directory,
        .old_directory_fd = old_directory_fd,
        .new_directory_fd = new_directory_fd,
        .sample = sample,
    };
    bool success = visit_regular_files(old_directory, compare_old_entry, &comparison) &&
                   visit_regular_files(new_directory, compare_new_entry, &comparison);

    if (close(new_directory_fd) == -1) {
        perror(new_directory);
        success = false;
    }
    if (close(old_directory_fd) == -1) {
        perror(old_directory);
        success = false;
    }
    if (sample == NULL && success && fflush(stdout) == EOF) {
        perror("Could not write the snapshot comparison");
        success = false;
    }
    if (!success)
        return SNAPSHOT_DIFF_ERROR;
    return comparison.changed ? SNAPSHOT_DIFF_CHANGED : SNAPSHOT_DIFF_EQUAL;
}

enum snapshot_diff_result compare_snapshots(const char* old_directory,
                                            const char* new_directory) {
    return compare_snapshot_directories(old_directory, new_directory, NULL);
}

static int create_sample_directory(int sample_fd,
                                   const char* name) {
    if (mkdirat(sample_fd, name, 0700) == -1) {
        perror(name);
        return -1;
    }

    int directory_fd = openat(sample_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directory_fd == -1)
        perror(name);
    return directory_fd;
}

static FILE* open_sample_stream(int sample_fd,
                                const char* name) {
    int file_fd = openat(sample_fd, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file_fd == -1) {
        perror(name);
        return NULL;
    }

    FILE* stream = fdopen(file_fd, "w");
    if (stream == NULL) {
        perror(name);
        close(file_fd);
    }
    return stream;
}

static bool save_sample_contents(int sample_fd,
                                 const char* old_directory,
                                 const char* new_directory) {
    int created_fd = create_sample_directory(sample_fd, "created");
    if (created_fd == -1)
        return false;

    int patches_fd = create_sample_directory(sample_fd, "patches");
    if (patches_fd == -1) {
        close(created_fd);
        return false;
    }

    bool success = false;
    FILE* operations = open_sample_stream(sample_fd, "operations");
    if (operations != NULL) {
        struct sample_output sample = {
            .operations = operations,
            .created_fd = created_fd,
            .patches_fd = patches_fd,
        };
        success = compare_snapshot_directories(old_directory, new_directory, &sample) != SNAPSHOT_DIFF_ERROR;
        if (fclose(operations) == EOF) {
            perror("Could not close the sample operations");
            success = false;
        }
    }

    if (close(patches_fd) == -1) {
        perror("Could not close the patches directory");
        success = false;
    }
    if (close(created_fd) == -1) {
        perror("Could not close the created files directory");
        success = false;
    }
    return success;
}

static bool write_sample_timestamp(int sample_fd,
                                   const struct timespec* time) {
    const char* temporary_name = ".timestamp.tmp";
    FILE* timestamp = open_sample_stream(sample_fd, temporary_name);
    if (timestamp == NULL)
        return false;

    bool success = fprintf(timestamp, "%jd.%09ld\n", (intmax_t)time->tv_sec, time->tv_nsec) >= 0;
    if (!success)
        perror("Could not write the sample timestamp");
    if (fclose(timestamp) == EOF) {
        perror("Could not close the sample timestamp");
        success = false;
    }
    if (success && renameat(sample_fd, temporary_name, sample_fd, "timestamp") == -1) {
        perror("Could not publish the sample timestamp");
        success = false;
    }
    if (!success && unlinkat(sample_fd, temporary_name, 0) == -1)
        perror("Could not remove the temporary timestamp");
    return success;
}

bool save_snapshot_sample(const char* old_directory,
                          const char* new_directory,
                          const char* sample_directory) {
    struct timespec time;
    if (clock_gettime(CLOCK_REALTIME, &time) == -1) {
        perror("Could not read the sample time");
        return false;
    }
    if (mkdir(sample_directory, 0700) == -1) {
        perror(sample_directory);
        return false;
    }

    int sample_fd = open(sample_directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (sample_fd == -1) {
        perror(sample_directory);
        return false;
    }

    /* A sample is ready once its timestamp is present. */
    bool success = save_sample_contents(sample_fd, old_directory, new_directory) && write_sample_timestamp(sample_fd, &time);
    close(sample_fd);
    return success;
}
