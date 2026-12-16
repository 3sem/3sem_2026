#ifndef COMMON_H
#define COMMON_H

#define _GNU_SOURCE

/* системные заголовки: всё, что нужно всем .c.
   _GNU_SOURCE — до <unistd.h>, иначе readlink/strdup могут быть implicit */
#include <unistd.h>      // readlink, close, fork, setsid, getopt, read/write
#include <stdio.h>       // FILE, fopen, fprintf, snprintf, popen, perror
#include <stdlib.h>      // calloc, malloc, free, atoi, exit, system, realloc
#include <stdbool.h>     // bool, true, false
#include <string.h>      // strcmp, strncmp, strncpy, strdup, strstr, memcpy
#include <errno.h>       // errno, EAGAIN
#include <signal.h>      // signal, SIGTERM, SIGINT, SIGPIPE, SIGHUP, SIG_IGN, sig_atomic_t
#include <fcntl.h>       // open, O_RDONLY, O_NONBLOCK
#include <getopt.h>      // getopt, optarg
#include <limits.h>      // PATH_MAX
#include <time.h>        // time_t, time, struct timespec, nanosleep
#include <dirent.h>      // DIR, opendir, readdir, closedir, struct dirent
#include <sys/types.h>   // pid_t, off_t
#include <sys/stat.h>    // stat, S_ISDIR, S_ISREG, mkdir, S_IRWXU...
#include <sys/wait.h>    // waitpid (для совместимости, если понадобится)
#include <sys/time.h>    // struct timeval (для select в run_interactive)

/* ---- пути ---- */
#define FIFO_PATH                   "/tmp/daemon_monitor_fifo"   // канал IPC в -d
#define BACKUP_DIR                  "/tmp/daemon_backups"       // куда пишем full_* и diff_*

/* ---- размеры и тайминги ---- */
#define MAX_PATH_LEN                4096     // размер буферов путей
#define MAX_FILES                   1000     // фикс. размер массива FileInfo (без realloc)
#define DEFAULT_SAMPLE_PERIOD_MS    10000    // 10 с — период авто-семпла в интерактиве
#define MAX_CMD_LEN                 256      // буфер для команды из FIFO/stdin
#define MAX_RESPONSE_LEN            8192     // буфер для show_sample / status

/* ---- запись о файле в «памяти» демона ---- */
typedef struct {
    char    path[MAX_PATH_LEN];  // полный путь (monitored_dir + "/" + name)
    time_t  mtime;               // last modification time (с прошлого семпла)
    off_t   size;                // размер
    bool    exists;              // false = был, но пропал (удалён); запись не стирается
} FileInfo;

/* ---- всё состояние мониторинга ---- */
typedef struct {
    FileInfo    files[MAX_FILES]; // фикс. массив (без capacity/realloc)
    size_t      file_count;       // сколько записей занято

    char       *monitored_dir;    // strdup(/proc/<pid>/cwd); free в cleanup
    pid_t       monitored_pid;    // -p <pid>

    int         sample_period_ms; // период авто-семпла, мс
    int         current_sample;   // номер текущего семпла (растёт)
    bool        first_backup_done;// был ли create_full_backup
} MonitorState;

/* ================= monitor.c ================= */

void  signal_handler(int sig);        // SIGTERM/SIGINT -> running = 0
void  daemonize(void);                // fork+setsid+chdir+close stdio+SIGHUP/SIGPIPE
char* get_process_cwd(pid_t pid);     // readlink /proc/<pid>/cwd

int   init_monitor_state   (MonitorState *state, pid_t pid);  // start
void  cleanup_monitor_state(MonitorState *state);              // free monitored_dir

int   run_daemon     (MonitorState *state);  // -d: FIFO + цикл nanosleep
int   run_interactive(MonitorState *state);  // -i: stdin + select(timeout)

/* ================= backup.c ================= */

int  create_full_backup       (MonitorState *state);  // первый семпл: all -> full_*
int  create_incremental_backup(MonitorState *state);  // changed -> diff_* / # DELETED
int  restore_file_to_sample   (MonitorState *state, const char *filename, int target_sample);
int  show_sample              (MonitorState *state, int sample, char *out, size_t out_len);
int  ensure_backup_dir        (void);                 // mkdir BACKUP_DIR

/* ================= IPC (в monitor.c) ================= */

int  init_ipc   (void);                        // stat -> mkfifo -> open(O_NONBLOCK)
void cleanup_ipc(void);                        // close + unlink FIFO
int  read_and_dispatch(MonitorState *state);   // <N> / show <N> / restore <file> <N> / exit

#endif /* COMMON_H */