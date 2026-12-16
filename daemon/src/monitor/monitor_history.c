#define _GNU_SOURCE

#include "monitor/monitor_history.h"
#include "files/file_scan.h"
#include "files/file_tree.h"
#include "snapshot/snapshot_capture.h"
#include "snapshot/snapshot_diff.h"
#include "snapshot/snapshot_restore.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

struct history_chain {
    char* directory;
    char* workspace;
    char* latest_snapshot;
    uintmax_t latest_number;
    uintmax_t base_number;
    uintmax_t max_snapshots;
    uintmax_t series;
    uintmax_t pid_start_time;
    long pid;
    struct history_chain* next;
};

struct monitor_history {
    const char* root;
    struct history_chain* oldest;
    struct history_chain* active;
    long max_snapshots;
};

enum sample_result {
    SAMPLE_SAVED,
    SAMPLE_RETRY,
    SAMPLE_STOP,
};

static char* base_path(const struct history_chain* history,
                       uintmax_t number) {
    if (number == 0)
        return join_path(history->directory, "base");
    return numbered_path(history->directory, "base", number);
}

static bool publish_index(const struct history_chain* history,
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
        remove_file_tree(AT_FDCWD, temporary);

done:
    free(destination);
    free(temporary);
    return success;
}

static enum sample_result publish_sample(struct history_chain* history,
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
        if (sample_published && !remove_file_tree(AT_FDCWD, destination))
            result = SAMPLE_STOP;
        if (base_created && !remove_file_tree(AT_FDCWD, new_base))
            result = SAMPLE_STOP;
    } else if (trim) {
        if (retired_sample != NULL && !remove_file_tree(AT_FDCWD, retired_sample))
            result = SAMPLE_STOP;
        if (!remove_file_tree(AT_FDCWD, old_base))
            result = SAMPLE_STOP;
    }
    free(destination);
    free(retired_sample);
    free(new_base);
    free(old_base);
    return result;
}

static enum sample_result record_sample(struct history_chain* history) {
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
    if (capture_snapshot(history->pid, history->pid_start_time, candidate) && save_snapshot_sample(previous, candidate, pending))
        result = publish_sample(history, pending, number);

    if (history->latest_number == number) {
        if (history->latest_snapshot != NULL && !remove_file_tree(AT_FDCWD, history->latest_snapshot))
            result = SAMPLE_STOP;
        free(history->latest_snapshot);
        history->latest_snapshot = candidate;
        candidate = NULL;
    }

done:
    if (candidate != NULL && !remove_file_tree(AT_FDCWD, candidate))
        result = SAMPLE_STOP;
    if (pending != NULL && !remove_file_tree(AT_FDCWD, pending))
        result = SAMPLE_STOP;
    free(initial);
    free(pending);
    free(candidate);
    return result;
}

static void free_history(struct history_chain* history) {
    free(history->latest_snapshot);
    free(history->workspace);
    free(history->directory);
    free(history);
}

static struct history_chain* create_history(const char* root,
                                            uintmax_t series,
                                            long pid,
                                            long max_snapshots) {
    struct history_chain* history = calloc(1, sizeof(*history));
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
            initialized = capture_snapshot(history->pid, history->pid_start_time, base) && publish_index(history, base, 0, 0);
    }

    free(base);
    if (!initialized) {
        remove_file_tree(AT_FDCWD, history->directory);
        free_history(history);
        return NULL;
    }
    return history;
}

static bool publish_active_history(const char* root,
                                   const struct history_chain* history) {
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
        remove_file_tree(AT_FDCWD, temporary);

done:
    free(destination);
    free(temporary);
    return success;
}

static bool trim_archive_base(struct history_chain* history) {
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
            success = remove_file_tree(AT_FDCWD, retired_sample);
            if (!remove_file_tree(AT_FDCWD, old_base))
                success = false;
        } else {
            remove_file_tree(AT_FDCWD, new_base);
        }
    }

    free(retired_sample);
    free(new_base);
    free(old_base);
    return success;
}

static bool remove_archive(struct history_chain* history) {
    if (history->series != 0)
        return remove_file_tree(AT_FDCWD, history->directory);

    /* The initial history shares its directory with the IPC and other series. */
    char* base = base_path(history, history->base_number);
    char* index = join_path(history->directory, "index");
    bool success = base != NULL && index != NULL && remove_file_tree(AT_FDCWD, index) && remove_file_tree(AT_FDCWD, base);
    if (!remove_file_tree(AT_FDCWD, history->workspace))
        success = false;
    free(index);
    free(base);
    return success;
}

static bool trim_archives(struct monitor_history* history) {
    uintmax_t count = 0;
    for (struct history_chain* chain = history->oldest; chain != NULL; chain = chain->next)
        count += chain->latest_number - chain->base_number + 1;

    while (count > (uintmax_t)history->max_snapshots && history->oldest != history->active) {
        struct history_chain* oldest = history->oldest;
        if (oldest->base_number < oldest->latest_number) {
            if (!trim_archive_base(oldest))
                return false;
        } else {
            if (!remove_archive(oldest))
                return false;
            history->oldest = oldest->next;
            free_history(oldest);
        }
        --count;
    }
    return count <= (uintmax_t)history->max_snapshots;
}

struct monitor_history* open_monitor_history(const char* root,
                                             long pid,
                                             long max_snapshots) {
    struct monitor_history* history = calloc(1, sizeof(*history));
    if (history == NULL) {
        perror("Could not allocate the monitor histories");
        return NULL;
    }

    struct history_chain* initial = create_history(root, 0, pid, max_snapshots);
    if (initial == NULL) {
        free(history);
        return NULL;
    }

    history->root = root;
    history->oldest = initial;
    history->active = initial;
    history->max_snapshots = max_snapshots;
    if (!publish_active_history(root, initial)) {
        close_monitor_history(history);
        return NULL;
    }
    return history;
}

bool close_monitor_history(struct monitor_history* history) {
    bool success = true;
    while (history->oldest != NULL) {
        struct history_chain* chain = history->oldest;
        history->oldest = chain->next;
        if (!remove_file_tree(AT_FDCWD, chain->workspace))
            success = false;
        free_history(chain);
    }
    free(history);
    return success;
}

bool record_monitor_sample(struct monitor_history* history) {
    return record_sample(history->active) != SAMPLE_STOP && trim_archives(history);
}

enum monitor_pid_result change_monitor_pid(struct monitor_history* history,
                                           long pid) {
    if (pid == history->active->pid) {
        uintmax_t start_time;
        if (!read_process_start_time(pid, &start_time))
            return MONITOR_PID_ERROR;
        if (start_time == history->active->pid_start_time)
            return MONITOR_PID_UNCHANGED;
    }
    if (history->active->series == UINTMAX_MAX)
        return MONITOR_PID_ERROR;

    struct history_chain* next = create_history(history->root, history->active->series + 1, pid, history->max_snapshots);
    if (next == NULL)
        return MONITOR_PID_ERROR;
    if (!publish_active_history(history->root, next)) {
        remove_file_tree(AT_FDCWD, next->directory);
        free_history(next);
        return MONITOR_PID_ERROR;
    }

    struct history_chain* previous = history->active;
    previous->next = next;
    history->active = next;
    bool success = true;
    if (previous->latest_snapshot != NULL) {
        success = remove_file_tree(AT_FDCWD, previous->latest_snapshot);
        free(previous->latest_snapshot);
        previous->latest_snapshot = NULL;
    }
    if (!trim_archives(history) || !success)
        return MONITOR_PID_FATAL;
    return MONITOR_PID_CHANGED;
}

struct monitor_history_view current_monitor_history(const struct monitor_history* history) {
    const struct history_chain* active = history->active;
    return (struct monitor_history_view){
        .directory = active->directory,
        .base_number = active->base_number,
        .latest_number = active->latest_number,
        .pid = active->pid,
    };
}
