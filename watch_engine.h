#ifndef WATCH_ENGINE_H
#define WATCH_ENGINE_H

#include "src_common.h"

typedef struct {
    char rel_path[PATH_MAX];
    mode_t mode;
    off_t size;
    time_t mtime_sec;
    long mtime_nsec;
    bool is_dir;
    bool is_symlink;
} TrackedEntry;

typedef struct {
    TrackedEntry *items;
    size_t count;
    size_t capacity;
} EntryManifest;

typedef struct {
    pid_t target_pid;
    long interval_ms;
    bool daemon_mode;
    volatile sig_atomic_t keep_running;

    char backup_root[PATH_MAX];
    char baseline_path[PATH_MAX];
    char current_path[PATH_MAX];
    char patches_path[PATH_MAX];
    char stat_copy_path[PATH_MAX];
    char stage_path[PATH_MAX];
    char retired_path[PATH_MAX];
    char fifo_path[PATH_MAX];
    char log_path[PATH_MAX];

    int fifo_read_fd;
    int fifo_dummy_write_fd;
    FILE *out_stream;

    unsigned long sample_seq;
    EntryManifest last_manifest;
} WatchContext;

void log_msg(WatchContext *ctx, const char *level, const char *fmt, ...);
void reply_msg(WatchContext *ctx, const char *fmt, ...);

bool resolve_proc_cwd(pid_t pid, char *out_cwd, size_t cap);
bool sync_proc_stat_file(WatchContext *ctx, pid_t pid);
bool prepare_backup_layout(WatchContext *ctx);
bool capture_initial_baseline(WatchContext *ctx, const char *target_dir);
bool evaluate_and_record_sample(WatchContext *ctx, const char *target_dir);
bool restore_from_sample(WatchContext *ctx, unsigned long sample_num,
                         const char *dest_dir);
void free_manifest(EntryManifest *manifest);

bool setup_signal_handlers(void);
bool become_background_daemon(WatchContext *ctx);

bool open_command_fifo(WatchContext *ctx);
void close_command_fifo(WatchContext *ctx);
void poll_command_sources(WatchContext *ctx, bool read_stdin);
void execute_command_line(WatchContext *ctx, char *line);

int run_watch_loop(WatchContext *ctx);

#endif /* WATCH_ENGINE_H */