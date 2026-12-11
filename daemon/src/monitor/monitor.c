#define _GNU_SOURCE

#include "monitor/monitor.h"
#include "monitor/daemonize.h"
#include "monitor/monitor_control.h"
#include "files/file_processing.h"
#include "files/file_scan.h"
#include "monitor/monitor_timer.h"
#include "snapshot/snapshot_diff.h"
#include "snapshot/snapshot_restore.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <unistd.h>

struct monitor_history {
    char* directory;
    char* workspace;
    char* latest_snapshot;
    uintmax_t latest_number;
    uintmax_t base_number;
    uintmax_t max_snapshots;
    uintmax_t series;
    uintmax_t pid_start_time;
    long pid;
    struct monitor_history* next;
};

struct monitor_session {
    const char* directory;
    struct monitor_history* oldest;
    struct monitor_history* active;
    long period_ms;
    long max_snapshots;
    struct timespec deadline;
    bool failed;
};

enum sample_result {
    SAMPLE_SAVED,
    SAMPLE_RETRY,
    SAMPLE_STOP,
};

enum timer_event {
    TIMER_TICK,
    TIMER_STOP,
    TIMER_ERROR,
};

static char* join_path(const char* directory,
                       const char* name) {
    char* path;
    if (asprintf(&path, "%s/%s", directory, name) < 0) {
        perror("Could not allocate a monitor path");
        return NULL;
    }
    return path;
}

static char* numbered_path(const char* directory,
                           const char* prefix,
                           uintmax_t number) {
    char* path;
    if (asprintf(&path, "%s/%s-%ju", directory, prefix, number) < 0) {
        perror("Could not allocate a numbered monitor path");
        return NULL;
    }
    return path;
}

static char* base_path(const struct monitor_history* history,
                       uintmax_t number) {
    if (number == 0)
        return join_path(history->directory, "base");
    return numbered_path(history->directory, "base", number);
}

static bool remove_tree(int parent_fd,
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
        if (!remove_tree(fd, entry->d_name))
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

static bool copy_text_entry(int directory_fd,
                            const char* name,
                            void* context) {
    enum file_kind kind = classify_file(directory_fd, name);
    if (kind != FILE_KIND_TEXT)
        return kind == FILE_KIND_BINARY;

    const int* snapshot_fd = context;
    return copy_regular_file(directory_fd, *snapshot_fd, name);
}

static bool process_is_current(const struct monitor_history* history) {
    uintmax_t start_time;
    if (!read_process_start_time(history->pid, &start_time))
        return false;
    if (start_time != history->pid_start_time) {
        fprintf(stderr, "The process using PID %ld has changed\n", history->pid);
        return false;
    }
    return true;
}

static bool take_snapshot(const struct monitor_history* history,
                          const char* path) {
    if (!process_is_current(history))
        return false;

    char* cwd = read_process_cwd(history->pid);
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
    return success && process_is_current(history);
}

static bool publish_index(const struct monitor_history* history,
                          const char* base,
                          uintmax_t first,
                          uintmax_t last) {
    char* temporary = join_path(history->workspace, "index.tmp");
    char* destination = join_path(history->directory, "index");
    bool success = false;

    if (temporary == NULL || destination == NULL)
        goto done;

    FILE* stream = fopen(temporary, "wx");
    if (stream == NULL) {
        perror(temporary);
        goto done;
    }
    success = fprintf(stream, "base %s\nfirst_sample %ju\nlast_sample %ju\n", strrchr(base, '/') + 1, first, last) >= 0;
    if (!success)
        perror(temporary);
    if (fclose(stream) == EOF) {
        perror(temporary);
        success = false;
    }
    if (success && rename(temporary, destination) == -1) {
        perror(destination);
        success = false;
    }
    if (!success)
        remove_tree(AT_FDCWD, temporary);

done:
    free(destination);
    free(temporary);
    return success;
}

static enum sample_result publish_sample(struct monitor_history* history,
                                         char* pending,
                                         uintmax_t number) {
    bool trim = number - history->base_number >= history->max_snapshots;
    uintmax_t next_base_number = history->base_number + (trim ? 1 : 0);
    char* old_base = base_path(history, history->base_number);
    char* new_base = trim ? base_path(history, next_base_number) : NULL;
    char* retired_sample =
        trim && next_base_number != number ? numbered_path(history->directory, "sample", next_base_number) : NULL;
    char* destination = next_base_number < number ? numbered_path(history->directory, "sample", number) : NULL;
    bool base_created = false;
    bool sample_published = false;
    enum sample_result result = SAMPLE_RETRY;

    if (old_base == NULL || (trim && new_base == NULL) || (trim && next_base_number != number && retired_sample == NULL) ||
        (next_base_number < number && destination == NULL))
        goto done;

    if (trim) {
        char* oldest = retired_sample == NULL ? pending : retired_sample;
        if (!restore_snapshot(old_base, new_base, 1, &oldest))
            goto done;
        base_created = true;
    }

    if (destination != NULL) {
        if (renameat2(AT_FDCWD, pending, AT_FDCWD, destination, RENAME_NOREPLACE) == -1) {
            perror(destination);
            goto done;
        }
        sample_published = true;
    }

    uintmax_t first_sample = next_base_number < number ? next_base_number + 1 : 0;
    if (!publish_index(history, trim ? new_base : old_base, first_sample, number))
        goto done;

    history->base_number = next_base_number;
    history->latest_number = number;
    result = SAMPLE_SAVED;

done:
    if (result == SAMPLE_RETRY) {
        if (sample_published && !remove_tree(AT_FDCWD, destination))
            result = SAMPLE_STOP;
        if (base_created && !remove_tree(AT_FDCWD, new_base))
            result = SAMPLE_STOP;
    } else if (trim) {
        if (retired_sample != NULL && !remove_tree(AT_FDCWD, retired_sample))
            result = SAMPLE_STOP;
        if (!remove_tree(AT_FDCWD, old_base))
            result = SAMPLE_STOP;
    }
    free(destination);
    free(retired_sample);
    free(new_base);
    free(old_base);
    return result;
}

static enum sample_result record_sample(struct monitor_history* history) {
    if (history->latest_number == UINTMAX_MAX) {
        fprintf(stderr, "The monitor exhausted its sample numbers\n");
        return SAMPLE_STOP;
    }

    uintmax_t number = history->latest_number + 1;
    char* candidate = numbered_path(history->workspace, "snapshot", number);
    char* pending = join_path(history->workspace, "pending");
    char* initial = history->latest_snapshot == NULL ? base_path(history, history->base_number) : NULL;
    const char* previous = history->latest_snapshot == NULL ? initial : history->latest_snapshot;
    enum sample_result result = SAMPLE_RETRY;

    if (candidate == NULL || pending == NULL || previous == NULL)
        goto done;
    if (take_snapshot(history, candidate) && save_snapshot_sample(previous, candidate, pending))
        result = publish_sample(history, pending, number);

    if (history->latest_number == number) {
        if (history->latest_snapshot != NULL && !remove_tree(AT_FDCWD, history->latest_snapshot))
            result = SAMPLE_STOP;
        free(history->latest_snapshot);
        history->latest_snapshot = candidate;
        candidate = NULL;
    }

done:
    if (candidate != NULL && !remove_tree(AT_FDCWD, candidate))
        result = SAMPLE_STOP;
    if (pending != NULL && !remove_tree(AT_FDCWD, pending))
        result = SAMPLE_STOP;
    free(initial);
    free(pending);
    free(candidate);
    return result;
}

static void free_history(struct monitor_history* history) {
    free(history->latest_snapshot);
    free(history->workspace);
    free(history->directory);
    free(history);
}

static struct monitor_history* create_history(const char* root,
                                              uintmax_t series,
                                              long pid,
                                              long max_snapshots) {
    struct monitor_history* history = calloc(1, sizeof(*history));
    if (history == NULL) {
        perror("Could not allocate a monitor history");
        return NULL;
    }
    history->directory = series == 0 ? strdup(root) : numbered_path(root, "series", series);
    history->series = series;
    history->pid = pid;
    history->max_snapshots = (uintmax_t)max_snapshots;

    if (history->directory == NULL || !read_process_start_time(pid, &history->pid_start_time)) {
        free_history(history);
        return NULL;
    }
    if (mkdir(history->directory, 0700) == -1) {
        perror(history->directory);
        free_history(history);
        return NULL;
    }

    history->workspace = join_path(history->directory, ".work");
    char* base = base_path(history, 0);
    bool initialized = false;
    if (history->workspace != NULL && base != NULL) {
        if (mkdir(history->workspace, 0700) == -1)
            perror(history->workspace);
        else
            initialized = take_snapshot(history, base) && publish_index(history, base, 0, 0);
    }

    free(base);
    if (!initialized) {
        remove_tree(AT_FDCWD, history->directory);
        free_history(history);
        return NULL;
    }
    return history;
}

static bool publish_active_history(const char* root,
                                   const struct monitor_history* history) {
    char* temporary = join_path(history->workspace, "current.tmp");
    char* destination = join_path(root, "current");
    bool success = false;

    if (temporary == NULL || destination == NULL)
        goto done;

    FILE* stream = fopen(temporary, "wx");
    if (stream == NULL) {
        perror(temporary);
        goto done;
    }
    const char* series = history->series == 0 ? "." : strrchr(history->directory, '/') + 1;
    success = fprintf(stream, "pid %ld\nhistory %s\n", history->pid, series) >= 0;
    if (!success)
        perror(temporary);
    if (fclose(stream) == EOF) {
        perror(temporary);
        success = false;
    }
    if (success && rename(temporary, destination) == -1) {
        perror(destination);
        success = false;
    }
    if (!success)
        remove_tree(AT_FDCWD, temporary);

done:
    free(destination);
    free(temporary);
    return success;
}

static bool trim_archive_base(struct monitor_history* history) {
    uintmax_t next_base_number = history->base_number + 1;
    char* old_base = base_path(history, history->base_number);
    char* new_base = base_path(history, next_base_number);
    char* retired_sample = numbered_path(history->directory, "sample", next_base_number);
    bool success = false;

    if (old_base != NULL && new_base != NULL && retired_sample != NULL &&
        restore_snapshot(old_base, new_base, 1, &retired_sample)) {
        uintmax_t first = next_base_number < history->latest_number ? next_base_number + 1 : 0;
        if (publish_index(history, new_base, first, history->latest_number)) {
            history->base_number = next_base_number;
            success = remove_tree(AT_FDCWD, retired_sample);
            if (!remove_tree(AT_FDCWD, old_base))
                success = false;
        } else {
            remove_tree(AT_FDCWD, new_base);
        }
    }

    free(retired_sample);
    free(new_base);
    free(old_base);
    return success;
}

static bool remove_archive(struct monitor_history* history) {
    if (history->series != 0)
        return remove_tree(AT_FDCWD, history->directory);

    /* The initial history shares its directory with the IPC and other series. */
    char* base = base_path(history, history->base_number);
    char* index = join_path(history->directory, "index");
    bool success = base != NULL && index != NULL && remove_tree(AT_FDCWD, index) && remove_tree(AT_FDCWD, base);
    if (!remove_tree(AT_FDCWD, history->workspace))
        success = false;
    free(index);
    free(base);
    return success;
}

static bool trim_archives(struct monitor_session* session) {
    uintmax_t count = 0;
    for (struct monitor_history* history = session->oldest; history != NULL; history = history->next)
        count += history->latest_number - history->base_number + 1;

    while (count > (uintmax_t)session->max_snapshots && session->oldest != session->active) {
        struct monitor_history* oldest = session->oldest;
        if (oldest->base_number < oldest->latest_number) {
            if (!trim_archive_base(oldest))
                return false;
        } else {
            if (!remove_archive(oldest))
                return false;
            session->oldest = oldest->next;
            free_history(oldest);
        }
        --count;
    }
    return count <= (uintmax_t)session->max_snapshots;
}

static bool set_next_deadline(struct monitor_session* session,
                              long period_ms) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("Could not read the monitor clock");
        return false;
    }
    session->period_ms = period_ms;
    session->deadline = add_timer_period(now, period_ms);
    return true;
}

static bool change_pid(struct monitor_session* session,
                       long pid) {
    if (pid == session->active->pid) {
        uintmax_t start_time;
        if (!read_process_start_time(pid, &start_time))
            return false;
        if (start_time == session->active->pid_start_time)
            return true;
    }
    if (session->active->series == UINTMAX_MAX)
        return false;

    struct monitor_history* next = create_history(session->directory, session->active->series + 1, pid, session->max_snapshots);
    if (next == NULL)
        return false;
    if (!publish_active_history(session->directory, next)) {
        remove_tree(AT_FDCWD, next->directory);
        free_history(next);
        return false;
    }

    struct monitor_history* previous = session->active;
    previous->next = next;
    session->active = next;
    if (previous->latest_snapshot != NULL) {
        if (!remove_tree(AT_FDCWD, previous->latest_snapshot))
            session->failed = true;
        free(previous->latest_snapshot);
        previous->latest_snapshot = NULL;
    }
    if (!trim_archives(session) || !set_next_deadline(session, session->period_ms))
        session->failed = true;
    return !session->failed;
}

static bool stream_history_file(FILE* reply,
                                const char* path) {
    FILE* file = fopen(path, "re");
    if (file == NULL) {
        perror(path);
        return false;
    }

    bool success = true;
    char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        if (fwrite(buffer, 1, count, reply) != count) {
            success = false;
            break;
        }
    }
    if (ferror(file)) {
        perror(path);
        success = false;
    }
    if (fclose(file) == EOF) {
        perror(path);
        success = false;
    }
    return success;
}

static bool show_sample_operations(FILE* reply,
                                   const char* sample) {
    char* path = join_path(sample, "operations");
    if (path == NULL)
        return false;
    FILE* operations = fopen(path, "re");
    if (operations == NULL)
        perror(path);
    free(path);
    if (operations == NULL)
        return false;

    char* operation = NULL;
    char* name = NULL;
    size_t operation_capacity = 0;
    size_t name_capacity = 0;
    bool success = true;

    while (true) {
        ssize_t operation_length = getdelim(&operation, &operation_capacity, '\0', operations);
        if (operation_length == -1) {
            success = feof(operations) && !ferror(operations);
            break;
        }
        ssize_t name_length = getdelim(&name, &name_capacity, '\0', operations);
        if (operation_length < 2 || operation[operation_length - 1] != '\0' || name_length < 2 || name[name_length - 1] != '\0' ||
            strchr(name, '/') != NULL || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            success = false;
            break;
        }

        const char* subdirectory;
        if (strcmp(operation, "CREATE") == 0)
            subdirectory = "created";
        else if (strcmp(operation, "MODIFY") == 0)
            subdirectory = "patches";
        else if (strcmp(operation, "DELETE") == 0)
            subdirectory = NULL;
        else {
            success = false;
            break;
        }
        if (fprintf(reply, "%s %s\n", operation, name) < 0) {
            success = false;
            break;
        }

        if (subdirectory != NULL) {
            char* payload = NULL;
            if (asprintf(&payload, "%s/%s/%s", sample, subdirectory, name) < 0) {
                perror("Could not allocate the sample payload path");
                success = false;
                break;
            }
            success = stream_history_file(reply, payload) && fputc('\n', reply) != EOF;
            free(payload);
            if (!success)
                break;
        }
    }

    free(name);
    free(operation);
    if (fclose(operations) == EOF)
        success = false;
    return success;
}

static bool show_recent_samples(const struct monitor_history* history,
                                uintmax_t count,
                                FILE* reply) {
    uintmax_t available = history->latest_number - history->base_number;
    if (available == 0)
        return fputs("No samples available\n", reply) >= 0;
    if (count > available)
        count = available;

    uintmax_t number = history->latest_number - count + 1;
    for (uintmax_t index = 0; index < count; ++index, ++number) {
        char* sample = numbered_path(history->directory, "sample", number);
        if (sample == NULL)
            return false;
        char* timestamp = join_path(sample, "timestamp");
        bool success = timestamp != NULL && fprintf(reply, "sample-%ju ", number) >= 0 && stream_history_file(reply, timestamp) &&
                       show_sample_operations(reply, sample);
        free(timestamp);
        free(sample);
        if (!success)
            return false;
    }
    return true;
}

static bool handle_monitor_command(const struct monitor_command* command,
                                   FILE* reply,
                                   void* context) {
    struct monitor_session* session = context;
    if (session->failed) {
        fputs("The monitor is stopping after a history error\n", reply);
        return false;
    }
    switch (command->kind) {
    case MONITOR_COMMAND_PERIOD:
        if (!set_next_deadline(session, command->value)) {
            fputs("Could not update the sampling period\n", reply);
            return false;
        }
        return fprintf(reply, "period %ld\n", session->period_ms) >= 0;
    case MONITOR_COMMAND_PID:
        if (!change_pid(session, command->value)) {
            fprintf(reply, "Could not switch to PID %ld\n", command->value);
            return false;
        }
        return fprintf(reply, "pid %ld\n", session->active->pid) >= 0;
    case MONITOR_COMMAND_DIFF:
        if (!show_recent_samples(session->active, (uintmax_t)command->value, reply)) {
            fputs("Could not read the requested samples\n", reply);
            return false;
        }
        return true;
    }
    return false;
}

static bool time_before(struct timespec left,
                        struct timespec right) {
    return left.tv_sec < right.tv_sec || (left.tv_sec == right.tv_sec && left.tv_nsec < right.tv_nsec);
}

static int poll_timeout(struct timespec now,
                        struct timespec deadline) {
    if (!time_before(now, deadline))
        return 0;

    time_t seconds = deadline.tv_sec - now.tv_sec;
    long nanoseconds = deadline.tv_nsec - now.tv_nsec;
    if (nanoseconds < 0) {
        --seconds;
        nanoseconds += 1000000000L;
    }
    return (int)(seconds * 1000 + (nanoseconds + 999999L) / 1000000L);
}

static enum timer_event wait_for_tick(struct monitor_session* session,
                                      struct monitor_control* control,
                                      int signal_fd) {
    struct pollfd descriptors[] = {
        {.fd = signal_fd, .events = POLLIN},
        {.fd = control->fifo_fd, .events = POLLIN},
    };
    while (true) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Could not read the monitor clock");
            return TIMER_ERROR;
        }
        int timeout = poll_timeout(now, session->deadline);
        int ready = poll(descriptors, sizeof(descriptors) / sizeof(descriptors[0]), timeout);
        if (ready == -1) {
            if (errno == EINTR)
                continue;
            perror("Could not wait for a monitor event");
            return TIMER_ERROR;
        }

        if (descriptors[0].revents & POLLIN) {
            struct signalfd_siginfo signal_info;
            if (read(signal_fd, &signal_info, sizeof(signal_info)) == (ssize_t)sizeof(signal_info))
                return TIMER_STOP;
            if (errno == EINTR || errno == EAGAIN)
                continue;
            perror("Could not read the monitor stop signal");
            return TIMER_ERROR;
        }
        if ((descriptors[0].revents | descriptors[1].revents) & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "A monitor event descriptor failed\n");
            return TIMER_ERROR;
        }
        if (ready == 0 || timeout == 0)
            return TIMER_TICK;
        if (descriptors[1].revents & POLLIN) {
            if (!read_monitor_control(control, handle_monitor_command, session) || session->failed)
                return TIMER_ERROR;
        }
    }
}

static bool monitor_loop(struct monitor_session* session,
                         struct monitor_control* control,
                         int signal_fd) {
    while (true) {
        enum timer_event event = wait_for_tick(session, control, signal_fd);
        if (event != TIMER_TICK)
            return event == TIMER_STOP;
        if (record_sample(session->active) == SAMPLE_STOP || !trim_archives(session))
            return false;

        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Could not read the monitor clock");
            return false;
        }
        do {
            session->deadline = add_timer_period(session->deadline, session->period_ms);
        } while (time_before(session->deadline, now));
    }
}

static char* publish_daemon_pid(const char* directory) {
    char* path = join_path(directory, "daemon.pid");
    if (path == NULL)
        return NULL;

    FILE* stream = fopen(path, "wxe");
    if (stream == NULL) {
        perror(path);
        free(path);
        return NULL;
    }

    bool success = fprintf(stream, "%jd\n", (intmax_t)getpid()) >= 0;
    if (!success)
        perror(path);
    if (fclose(stream) == EOF) {
        perror(path);
        success = false;
    }
    if (!success) {
        remove_tree(AT_FDCWD, path);
        free(path);
        return NULL;
    }
    return path;
}

static bool notify_monitor_ready(int* startup_fd) {
    if (*startup_fd == -1)
        return true;

    const char ready = '1';
    ssize_t count;
    do {
        count = write(*startup_fd, &ready, 1);
    } while (count == -1 && errno == EINTR);
    if (count != 1)
        perror("Could not send daemon startup status");

    close(*startup_fd);
    *startup_fd = -1;
    return count == 1;
}

static bool monitor_directory(long pid,
                              const char* directory,
                              long period_ms,
                              long max_snapshots,
                              const sigset_t* signals,
                              int* startup_fd) {
    struct monitor_history* initial = create_history(directory, 0, pid, max_snapshots);
    if (initial == NULL)
        return false;

    struct monitor_session session = {
        .directory = directory,
        .oldest = initial,
        .active = initial,
        .period_ms = period_ms,
        .max_snapshots = max_snapshots,
    };
    bool success = false;
    bool configured = publish_active_history(directory, initial);
    char* daemon_pid = NULL;
    if (configured && *startup_fd != -1) {
        if (redirect_daemon_streams(directory))
            daemon_pid = publish_daemon_pid(directory);
        configured = daemon_pid != NULL;
    }

    if (configured) {
        int signal_fd = signalfd(-1, signals, SFD_NONBLOCK | SFD_CLOEXEC);
        if (signal_fd == -1) {
            perror("Could not create the monitor signal descriptor");
        } else {
            struct monitor_control control;
            if (open_monitor_control(&control, directory)) {
                if (set_next_deadline(&session, period_ms) && notify_monitor_ready(startup_fd))
                    success = monitor_loop(&session, &control, signal_fd);
                if (!close_monitor_control(&control))
                    success = false;
            }
            close(signal_fd);
        }
    }

    while (session.oldest != NULL) {
        struct monitor_history* history = session.oldest;
        session.oldest = history->next;
        if (!remove_tree(AT_FDCWD, history->workspace))
            success = false;
        free_history(history);
    }
    if (daemon_pid != NULL) {
        if (unlink(daemon_pid) == -1) {
            perror(daemon_pid);
            success = false;
        }
        free(daemon_pid);
    }
    return success;
}

static bool run_monitor_with_status(long pid,
                                    const char* history_directory,
                                    long period_ms,
                                    long max_snapshots,
                                    int startup_fd) {
    sigset_t signals;
    sigset_t previous_signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, &previous_signals) == -1) {
        perror("Could not block monitor stop signals");
        if (startup_fd != -1)
            close(startup_fd);
        return false;
    }

    bool success = monitor_directory(pid, history_directory, period_ms, max_snapshots, &signals, &startup_fd);
    if (startup_fd != -1)
        close(startup_fd);
    if (sigprocmask(SIG_SETMASK, &previous_signals, NULL) == -1) {
        perror("Could not restore the signal mask");
        return false;
    }
    return success;
}

bool run_monitor(long pid,
                 const char* history_directory,
                 long period_ms,
                 long max_snapshots) {
    return run_monitor_with_status(pid, history_directory, period_ms, max_snapshots, -1);
}

bool run_monitor_detached(long pid,
                          const char* history_directory,
                          long period_ms,
                          long max_snapshots,
                          int startup_fd) {
    return run_monitor_with_status(pid, history_directory, period_ms, max_snapshots, startup_fd);
}
