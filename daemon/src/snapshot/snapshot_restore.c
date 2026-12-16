#define _GNU_SOURCE

#include "snapshot/snapshot_restore.h"
#include "files/file_processing.h"
#include "files/file_scan.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static bool copy_base_entry(int directory_fd,
                            const char* name,
                            void* context) {
    const int* output_fd = context;
    return copy_regular_file(directory_fd, *output_fd, name);
}

static bool require_regular_file(int directory_fd,
                                 const char* name) {
    struct stat info;
    if (fstatat(directory_fd, name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
        perror(name);
        return false;
    }
    if (!S_ISREG(info.st_mode)) {
        fprintf(stderr, "Expected a regular file: %s\n", name);
        return false;
    }
    return true;
}

static int open_sample_file(int directory_fd,
                            const char* name) {
    int fd = openat(directory_fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd == -1) {
        perror(name);
        return -1;
    }

    struct stat info;
    if (fstat(fd, &info) == -1) {
        perror(name);
        close(fd);
        return -1;
    }
    if (!S_ISREG(info.st_mode)) {
        fprintf(stderr, "Expected a regular file: %s\n", name);
        close(fd);
        return -1;
    }
    return fd;
}

static int open_sample_subdirectory(int sample_fd,
                                    const char* name) {
    int fd = openat(sample_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1)
        perror(name);
    return fd;
}

static bool run_patch(int output_fd,
                      int patch_fd,
                      int result_fd,
                      const char* name) {
    const char* operand = strcmp(name, "-") == 0 ? "./-" : name;
    pid_t child = fork();
    if (child == -1) {
        perror("Could not start patch");
        return false;
    }
    if (child == 0) {
        if (fchdir(output_fd) == -1 || dup2(patch_fd, STDIN_FILENO) == -1 || dup2(result_fd, STDOUT_FILENO) == -1)
            _exit(126);

        execlp("patch", "patch", "--quiet", "--batch", "--forward", "--fuzz=0", "--no-backup-if-mismatch", "--reject-file=-",
               "--output=-", "--", operand, (char*)NULL);
        _exit(127);
    }

    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        perror("Could not wait for patch");
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "Could not apply patch for %s\n", name);
        return false;
    }
    return true;
}

static bool apply_file_patch(int output_fd,
                             int patches_fd,
                             const char* name) {
    if (!require_regular_file(output_fd, name))
        return false;
    int patch_fd = open_sample_file(patches_fd, name);
    if (patch_fd == -1)
        return false;

    char temporary_path[64];
    int length = snprintf(temporary_path, sizeof(temporary_path), "/proc/self/fd/%d/.daemon-patch-XXXXXX", output_fd);
    if (length < 0 || (size_t)length >= sizeof(temporary_path)) {
        fprintf(stderr, "Could not format the temporary patch output path\n");
        close(patch_fd);
        return false;
    }

    int result_fd = mkostemp(temporary_path, O_CLOEXEC);
    if (result_fd == -1) {
        perror("Could not create temporary patch output");
        close(patch_fd);
        return false;
    }

    /* Let patch stream bytes and use renameat for the original filename. */
    bool success = run_patch(output_fd, patch_fd, result_fd, name);
    close(patch_fd);
    if (close(result_fd) == -1) {
        perror("Could not close the temporary patch output");
        success = false;
    }

    const char* temporary_name = strrchr(temporary_path, '/') + 1;
    if (success && renameat(output_fd, temporary_name, output_fd, name) == -1) {
        perror(name);
        success = false;
    }
    if (!success && unlinkat(output_fd, temporary_name, 0) == -1)
        perror(temporary_path);
    return success;
}

static bool apply_operation(const char* operation,
                            const char* name,
                            int output_fd,
                            int created_fd,
                            int patches_fd) {
    if (strcmp(operation, "CREATE") == 0)
        return copy_regular_file(created_fd, output_fd, name);
    if (strcmp(operation, "MODIFY") == 0)
        return apply_file_patch(output_fd, patches_fd, name);
    if (strcmp(operation, "DELETE") == 0) {
        if (!require_regular_file(output_fd, name))
            return false;
        if (unlinkat(output_fd, name, 0) == -1) {
            perror(name);
            return false;
        }
        return true;
    }

    fprintf(stderr, "Unknown sample operation: %s\n", operation);
    return false;
}

static bool apply_operations(FILE* operations,
                             int output_fd,
                             int created_fd,
                             int patches_fd) {
    char* operation = NULL;
    char* name = NULL;
    size_t operation_capacity = 0;
    size_t name_capacity = 0;
    bool success = true;

    while (true) {
        ssize_t operation_length = getdelim(&operation, &operation_capacity, '\0', operations);
        if (operation_length == -1) {
            if (!feof(operations) || ferror(operations)) {
                perror("Could not read sample operations");
                success = false;
            }
            break;
        }
        if (operation_length < 2 || operation[operation_length - 1] != '\0') {
            fprintf(stderr, "Incomplete sample operation\n");
            success = false;
            break;
        }

        ssize_t name_length = getdelim(&name, &name_capacity, '\0', operations);
        if (name_length < 2 || name[name_length - 1] != '\0' || strchr(name, '/') != NULL || strcmp(name, ".") == 0 ||
            strcmp(name, "..") == 0) {
            fprintf(stderr, "Missing or invalid filename in the sample operations\n");
            success = false;
            break;
        }

        if (!apply_operation(operation, name, output_fd, created_fd, patches_fd)) {
            success = false;
            break;
        }
    }

    free(name);
    free(operation);
    return success;
}

static FILE* open_sample_operations(int sample_fd) {
    int fd = open_sample_file(sample_fd, "operations");
    if (fd == -1)
        return NULL;

    FILE* stream = fdopen(fd, "r");
    if (stream == NULL) {
        perror("operations");
        close(fd);
    }
    return stream;
}

static bool apply_sample_contents(int sample_fd,
                                  int output_fd) {
    int created_fd = open_sample_subdirectory(sample_fd, "created");
    if (created_fd == -1)
        return false;

    int patches_fd = open_sample_subdirectory(sample_fd, "patches");
    if (patches_fd == -1) {
        close(created_fd);
        return false;
    }

    bool success = false;
    FILE* operations = open_sample_operations(sample_fd);
    if (operations != NULL) {
        success = apply_operations(operations, output_fd, created_fd, patches_fd);
        if (fclose(operations) == EOF) {
            perror("Could not close the sample operations");
            success = false;
        }
    }

    close(patches_fd);
    close(created_fd);
    return success;
}

static bool apply_sample(int output_fd,
                         const char* sample_directory) {
    int sample_fd = open(sample_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (sample_fd == -1) {
        perror(sample_directory);
        return false;
    }

    struct stat timestamp;
    bool ready = fstatat(sample_fd, "timestamp", &timestamp, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(timestamp.st_mode) &&
                 timestamp.st_size > 0;
    if (!ready)
        fprintf(stderr, "Sample has no ready timestamp: %s\n", sample_directory);

    bool success = ready && apply_sample_contents(sample_fd, output_fd);
    close(sample_fd);
    return success;
}

static char* create_restore_directory(const char* destination) {
    const char* slash = strrchr(destination, '/');
    size_t parent_length = slash == NULL ? 0 : (size_t)(slash - destination) + 1;
    const char staging_name[] = ".daemon-restore-XXXXXX";
    char* path = malloc(parent_length + sizeof(staging_name));
    if (path == NULL) {
        perror("Could not allocate the restore directory path");
        return NULL;
    }

    memcpy(path, destination, parent_length);
    memcpy(path + parent_length, staging_name, sizeof(staging_name));
    if (mkdtemp(path) == NULL) {
        perror(path);
        free(path);
        return NULL;
    }
    return path;
}

static void discard_restore_directory(const char* path) {
    DIR* directory = opendir(path);
    if (directory != NULL) {
        int directory_fd = dirfd(directory);
        while (true) {
            errno = 0;
            struct dirent* entry = readdir(directory);
            if (entry == NULL) {
                if (errno != 0)
                    perror(path);
                break;
            }
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                continue;
            if (unlinkat(directory_fd, entry->d_name, 0) == -1)
                perror(entry->d_name);
        }
        if (closedir(directory) == -1)
            perror(path);
    }
    if (rmdir(path) == -1)
        perror(path);
}

bool restore_snapshot(const char* base_directory,
                      const char* output_directory,
                      int sample_count,
                      char* const sample_directories[]) {
    size_t destination_length = strlen(output_directory);
    while (destination_length > 1 && output_directory[destination_length - 1] == '/')
        --destination_length;
    if (destination_length == 0) {
        fprintf(stderr, "The restore output directory is empty\n");
        return false;
    }

    char* destination = strndup(output_directory, destination_length);
    if (destination == NULL) {
        perror("Could not allocate the restore output path");
        return false;
    }
    struct stat existing;
    if (lstat(destination, &existing) == 0) {
        fprintf(stderr, "Restore output already exists: %s\n", destination);
        free(destination);
        return false;
    }
    if (errno != ENOENT) {
        perror(destination);
        free(destination);
        return false;
    }

    char* staging = create_restore_directory(destination);
    if (staging == NULL) {
        free(destination);
        return false;
    }

    bool success = false;
    int output_fd = open(staging, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (output_fd == -1) {
        perror(staging);
    } else {
        success = visit_regular_files(base_directory, copy_base_entry, &output_fd);
        for (int index = 0; index < sample_count && success; ++index)
            success = apply_sample(output_fd, sample_directories[index]);

        if (close(output_fd) == -1) {
            perror(staging);
            success = false;
        }
    }

    if (success && renameat2(AT_FDCWD, staging, AT_FDCWD, destination, RENAME_NOREPLACE) == -1) {
        perror(destination);
        success = false;
    }
    if (!success)
        discard_restore_directory(staging);

    free(staging);
    free(destination);
    return success;
}
