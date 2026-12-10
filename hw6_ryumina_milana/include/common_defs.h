#ifndef COMMON_H
#define COMMON_H

#define _GNU_SOURCE

#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <time.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/time.h>

#define FIFO_PATH                   "/tmp/daemon_monitor_fifo"
#define BACKUP_DIR                  "/tmp/daemon_backups"

#define MAX_PATH_LEN                4096
#define MAX_FILES                   1000
#define DEFAULT_SAMPLE_PERIOD_MS    10000
#define MAX_CMD_LEN                 256
#define MAX_RESPONSE_LEN            8192

typedef struct {
    char    path[MAX_PATH_LEN];
    time_t  mtime;
    off_t   size;
    bool    exists;
} FileInfo;

typedef struct {
    FileInfo    files[MAX_FILES];
    size_t      file_count;

    char       *monitored_dir;
    pid_t       monitored_pid;

    int         sample_period_ms;
    int         current_sample;
    bool        first_backup_done;
} MonitorState;

/* monitor.c */
void  signal_handler(int sig);
void  daemonize(void);
char* get_process_cwd(pid_t pid);

int   init_monitor_state   (MonitorState *state, pid_t pid);
void  cleanup_monitor_state(MonitorState *state);

int   run_daemon     (MonitorState *state);
int   run_interactive(MonitorState *state);

/* backup.c */
int  create_full_backup       (MonitorState *state);
int  create_incremental_backup(MonitorState *state);
int  restore_file_to_sample   (MonitorState *state, const char *filename, int target_sample);
int  show_sample              (MonitorState *state, int sample, char *out, size_t out_len);
int  ensure_backup_dir        (void);

/* IPC (в monitor.c) */
int  init_ipc   (void);
void cleanup_ipc(void);
int  read_and_dispatch(MonitorState *state);

#endif /* COMMON_H */