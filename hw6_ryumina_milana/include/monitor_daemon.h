#ifndef MONITOR_DAEMON_H
#define MONITOR_DAEMON_H

#include "common_defs.h"
#include "config_parser.h"

#include <sys/types.h>
#include <sys/inotify.h>
#include <time.h>

#define FIFO_PATH   "/tmp/daemon_monitor_fifo"
#define BACKUP_DIR  "/tmp/daemon_backups"

#define MAX_PATH_LEN                4096
#define MAX_FILES                   1000
#define DEFAULT_SAMPLE_PERIOD_MS    10000

typedef struct {
    char    path[MAX_PATH_LEN];
    time_t  mtime;
    off_t   size;
    bool    exists;
} FileInfo;

// Structure to track inotify watch descriptors and their paths
typedef struct {
    int     wd;         // Watch descriptor
    char    *path;      // Full path to the watched directory
} WatchInfo;

typedef struct {

    FileInfo    *files;

    size_t      file_count;

    size_t      capacity;

    char        *monitored_dir;

    pid_t       monitored_pid;

    int         sample_period_ms;

    int         current_sample;

    bool        first_backup_done;

    int         inotify_fd;

    WatchInfo   *watch_list;
    size_t      watch_count;
    size_t      watch_capacity;

    char        **changed_files_queue;

    size_t      changed_files_count;
} MonitorState;

void signal_handler(int sig);
void daemonize(void);
char* get_process_cwd(pid_t pid);

int     init_monitor_state     (MonitorState *state, pid_t pid);
void    cleanup_monitor_state  (MonitorState *state);
int     init_inotify           (MonitorState *state);
void    cleanup_inotify        (MonitorState *state);
int     process_inotify_events (MonitorState *state);

int     add_inotify_watch_recursive(MonitorState *state, const char *path);
const char* get_watch_path(MonitorState *state, int wd);

int run_daemon      (MonitorState *state);
int run_interactive (MonitorState *state);

#endif //MONITOR_DAEMON_H


