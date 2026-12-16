#include "monitor.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define LINE_SIZE 4096

static volatile sig_atomic_t stop_requested = 0;

static void OnSignal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static long long NowMs(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

int GetProcessDir(int pid, char* out)
{
    char link_path[64];
    snprintf(link_path, sizeof(link_path), "/proc/%d/cwd", pid);
    ssize_t bytes_read = readlink(link_path, out, PATH_MAX - 1);
    if (bytes_read < 0) {
        return -1;
    }
    out[bytes_read] = '\0';
    return 0;
}

int MonitorStart(Monitor* m, int pid, const char* watch_dir)
{
    if (BackupInit(&m->backup, watch_dir, m->data_dir, pid) < 0) {
        fprintf(stderr, "cannot create backup in %s\n", m->data_dir);
        return -1;
    }
    m->pid = pid;
    printf("watching %s (pid %d), backup in %s\n", watch_dir, pid, m->backup.store_dir);
    fflush(stdout);
    return 0;
}

static void PrintHelp(FILE* out)
{
    fprintf(out,
            "commands:\n"
            "  status            current state\n"
            "  diff              last diff\n"
            "  back K            diffs of last K samples\n"
            "  list              list of samples\n"
            "  period MS         set sampling period\n"
            "  pid N             watch another process\n"
            "  restore K DIR     restore files as they were at sample K (0 = start) into DIR\n"
            "  stop              stop the daemon\n");
}

static void ExecCommand(Monitor* m, const char* line, FILE* out)
{
    char cmd[64] = {0};
    char arg_str[1024] = {0};
    int arg = 0;
    int parsed = sscanf(line, "%63s %d %1023s", cmd, &arg, arg_str);
    if (parsed <= 0) {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        PrintHelp(out);
    } else if (strcmp(cmd, "status") == 0) {
        fprintf(out, "pid %d, dir %s\nperiod %d ms, samples %d\nbackup %s\n", m->pid,
                m->backup.watch_dir, m->period_ms, m->backup.sample, m->backup.store_dir);
    } else if (strcmp(cmd, "diff") == 0) {
        BackupPrint(&m->backup, m->backup.sample, m->backup.sample, out);
    } else if (strcmp(cmd, "back") == 0 && parsed >= 2 && arg > 0) {
        BackupPrint(&m->backup, m->backup.sample - arg + 1, m->backup.sample, out);
    } else if (strcmp(cmd, "list") == 0) {
        BackupList(&m->backup, out);
    } else if (strcmp(cmd, "period") == 0 && parsed >= 2 && arg >= 10) {
        m->period_ms = arg;
        fprintf(out, "period set to %d ms\n", arg);
    } else if (strcmp(cmd, "pid") == 0 && parsed >= 2) {
        char dir[PATH_MAX];
        if (GetProcessDir(arg, dir) < 0) {
            fprintf(out, "cannot read /proc/%d/cwd\n", arg);
        } else if (MonitorStart(m, arg, dir) == 0) {
            fprintf(out, "now watching %s (pid %d)\n", dir, arg);
        }
    } else if (strcmp(cmd, "restore") == 0 && parsed == 3) {
        int restore_status = BackupRestore(&m->backup, arg, arg_str);
        if (restore_status == -1) {
            fprintf(out, "no sample %d\n", arg);
        } else if (restore_status < 0) {
            fprintf(out, "cannot prepare restore dir %s\n", arg_str);
        } else {
            fprintf(out, "restored sample %d into %s\n", arg, arg_str);
        }
    } else if (strcmp(cmd, "stop") == 0) {
        m->running = 0;
        fprintf(out, "stopping\n");
    } else {
        fprintf(out, "unknown command, try: help\n");
    }
}

static FILE* OpenReply(Monitor* m)
{
    for (int attempt = 0; attempt < 50; attempt++) {
        int reply_fd = open(m->reply_fifo, O_WRONLY | O_NONBLOCK);
        if (reply_fd >= 0) {
            fcntl(reply_fd, F_SETFL, 0);
            return fdopen(reply_fd, "w");
        }
        usleep(20000);
    }
    return NULL;
}

static void ReadCommands(Monitor* m, int fd, char* buf, size_t* len, int from_fifo)
{
    ssize_t bytes_read = read(fd, buf + *len, LINE_SIZE - 1 - *len);
    if (bytes_read <= 0) {
        if (bytes_read == 0 && !from_fifo) {
            m->running = 0;
        }
        return;
    }
    *len += (size_t)bytes_read;

    char* start = buf;
    char* newline = NULL;
    while ((newline = memchr(start, '\n', (size_t)(buf + *len - start))) != NULL) {
        *newline = '\0';
        FILE* out = stdout;
        if (from_fifo) {
            FILE* reply_stream = OpenReply(m);
            if (reply_stream != NULL) {
                out = reply_stream;
            }
        }
        ExecCommand(m, start, out);
        if (out != stdout) {
            fclose(out);
        }
        fflush(stdout);
        start = newline + 1;
    }

    *len = (size_t)(buf + *len - start);
    memmove(buf, start, *len);
    if (*len == LINE_SIZE - 1) {
        *len = 0;
    }
}

void MonitorRun(Monitor* m)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = OnSignal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    snprintf(m->control_fifo, sizeof(m->control_fifo), "%s/control.fifo", m->data_dir);
    snprintf(m->reply_fifo, sizeof(m->reply_fifo), "%s/reply.fifo", m->data_dir);
    mkfifo(m->control_fifo, 0600);
    mkfifo(m->reply_fifo, 0600);
    int ctl_fd = open(m->control_fifo, O_RDWR | O_NONBLOCK);
    if (ctl_fd < 0) {
        perror("open control fifo");
        return;
    }

    char fifo_buf[LINE_SIZE];
    char stdin_buf[LINE_SIZE];
    size_t fifo_len = 0;
    size_t stdin_len = 0;
    long long next_sample = NowMs() + m->period_ms;
    m->running = 1;

    if (m->interactive) {
        PrintHelp(stdout);
    }

    while (m->running && !stop_requested) {
        struct pollfd fds[2] = {{ctl_fd, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
        int timeout = (int)(next_sample - NowMs());
        if (timeout < 0) {
            timeout = 0;
        }

        nfds_t nfds = 1;
        if (m->interactive) {
            nfds = 2;
        }

        int ret = poll(fds, nfds, timeout);
        if (ret < 0 && errno != EINTR) {
            break;
        }

        if (ret > 0 && (fds[0].revents & POLLIN)) {
            ReadCommands(m, ctl_fd, fifo_buf, &fifo_len, 1);
        }
        if (ret > 0 && m->interactive && (fds[1].revents & (POLLIN | POLLHUP))) {
            ReadCommands(m, STDIN_FILENO, stdin_buf, &stdin_len, 0);
        }

        if (NowMs() >= next_sample) {
            int changed = BackupSample(&m->backup);
            if (changed > 0) {
                printf("sample %d: %d file(s) changed\n", m->backup.sample, changed);
                fflush(stdout);
            }
            next_sample = NowMs() + m->period_ms;
        }
    }

    close(ctl_fd);
}

void MonitorStop(Monitor* m)
{
    unlink(m->control_fifo);
    unlink(m->reply_fifo);
    printf("monitor stopped\n");
}

static void OnAlarm(int sig)
{
    (void)sig;
}

int SendCommand(const char* data_dir, const char* command)
{
    char ctl_path[PATH_MAX];
    char reply_path[PATH_MAX];
    snprintf(ctl_path, sizeof(ctl_path), "%s/control.fifo", data_dir);
    snprintf(reply_path, sizeof(reply_path), "%s/reply.fifo", data_dir);

    int ctl_fd = open(ctl_path, O_WRONLY | O_NONBLOCK);
    if (ctl_fd < 0) {
        fprintf(stderr, "daemon is not running (no %s)\n", ctl_path);
        return 1;
    }

    char line[LINE_SIZE];
    int len = 0;
    char cmd_name[64] = {0};
    char raw_dir[1024] = {0};
    int sample_num = 0;
    int parsed = sscanf(command, "%63s %d %1023s", cmd_name, &sample_num, raw_dir);

    if (parsed == 3 && strcmp(cmd_name, "restore") == 0 && raw_dir[0] != '/') {
        char current_dir[2048];
        if (getcwd(current_dir, sizeof(current_dir)) != NULL) {
            len = snprintf(line, sizeof(line), "restore %d %s/%s\n", sample_num, current_dir, raw_dir);
        } else {
            len = snprintf(line, sizeof(line), "%s\n", command);
        }
    } else {
        len = snprintf(line, sizeof(line), "%s\n", command);
    }

    if (len < 0 || (size_t)len >= sizeof(line)) {
        fprintf(stderr, "command is too long\n");
        close(ctl_fd);
        return 1;
    }

    if (write(ctl_fd, line, (size_t)len) != len) {
        perror("write");
        close(ctl_fd);
        return 1;
    }
    close(ctl_fd);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = OnAlarm;
    sigaction(SIGALRM, &sa, NULL);
    alarm(3);
    int reply_fd = open(reply_path, O_RDONLY);
    alarm(0);
    if (reply_fd < 0) {
        fprintf(stderr, "no answer from daemon\n");
        return 1;
    }

    char buffer[4096];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(reply_fd, buffer, sizeof(buffer))) > 0) {
        fwrite(buffer, 1, (size_t)bytes_read, stdout);
    }
    close(reply_fd);
    return 0;
}