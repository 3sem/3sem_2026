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

#define LINE_SIZE 1024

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
    char link[64];
    snprintf(link, sizeof(link), "/proc/%d/cwd", pid);
    ssize_t n = readlink(link, out, PATH_MAX - 1);
    if (n < 0)
        return -1;
    out[n] = '\0';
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
    char cmd[64] = {0}, arg_str[1024] = {0};
    int arg = 0;
    int n = sscanf(line, "%63s %d %1023s", cmd, &arg, arg_str);
    if (n <= 0)
        return;

    if (!strcmp(cmd, "help")) {
        PrintHelp(out);
    } else if (!strcmp(cmd, "status")) {
        fprintf(out, "pid %d, dir %s\nperiod %d ms, samples %d\nbackup %s\n", m->pid,
                m->backup.watch_dir, m->period_ms, m->backup.sample, m->backup.store_dir);
    } else if (!strcmp(cmd, "diff")) {
        BackupPrint(&m->backup, m->backup.sample, m->backup.sample, out);
    } else if (!strcmp(cmd, "back") && n >= 2 && arg > 0) {
        BackupPrint(&m->backup, m->backup.sample - arg + 1, m->backup.sample, out);
    } else if (!strcmp(cmd, "list")) {
        BackupList(&m->backup, out);
    } else if (!strcmp(cmd, "period") && n >= 2 && arg >= 10) {
        m->period_ms = arg;
        fprintf(out, "period set to %d ms\n", arg);
    } else if (!strcmp(cmd, "pid") && n >= 2) {
        char dir[PATH_MAX];
        if (GetProcessDir(arg, dir) < 0)
            fprintf(out, "cannot read /proc/%d/cwd\n", arg);
        else if (MonitorStart(m, arg, dir) == 0)
            fprintf(out, "now watching %s (pid %d)\n", dir, arg);
    } else if (!strcmp(cmd, "restore") && n == 3) {
        if (BackupRestore(&m->backup, arg, arg_str) < 0)
            fprintf(out, "no sample %d\n", arg);
        else
            fprintf(out, "restored sample %d into %s\n", arg, arg_str);
    } else if (!strcmp(cmd, "stop")) {
        m->running = 0;
        fprintf(out, "stopping\n");
    } else {
        fprintf(out, "unknown command, try: help\n");
    }
}

static FILE* OpenReply(Monitor* m)
{
    for (int i = 0; i < 50; i++) {
        int fd = open(m->reply_fifo, O_WRONLY | O_NONBLOCK);
        if (fd >= 0) {
            fcntl(fd, F_SETFL, 0);
            return fdopen(fd, "w");
        }
        usleep(20000);
    }
    return NULL;
}

static void ReadCommands(Monitor* m, int fd, char* buf, size_t* len, int from_fifo)
{
    ssize_t n = read(fd, buf + *len, LINE_SIZE - 1 - *len);
    if (n <= 0) {
        if (n == 0 && !from_fifo)
            m->running = 0;
        return;
    }
    *len += n;

    char* start = buf;
    char* nl;
    while ((nl = memchr(start, '\n', buf + *len - start))) {
        *nl = '\0';
        FILE* out = from_fifo ? OpenReply(m) : stdout;
        ExecCommand(m, start, out ? out : stdout);
        if (out && out != stdout)
            fclose(out);
        fflush(stdout);
        start = nl + 1;
    }

    *len = buf + *len - start;
    memmove(buf, start, *len);
    if (*len == LINE_SIZE - 1)
        *len = 0;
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
    int ctl = open(m->control_fifo, O_RDWR | O_NONBLOCK);
    if (ctl < 0) {
        perror("open control fifo");
        return;
    }

    char fifo_buf[LINE_SIZE], stdin_buf[LINE_SIZE];
    size_t fifo_len = 0, stdin_len = 0;
    long long next_sample = NowMs() + m->period_ms;
    m->running = 1;

    if (m->interactive)
        PrintHelp(stdout);

    while (m->running && !stop_requested) {
        struct pollfd fds[2] = {{ctl, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
        int timeout = (int)(next_sample - NowMs());
        if (timeout < 0)
            timeout = 0;

        int ret = poll(fds, m->interactive ? 2 : 1, timeout);
        if (ret < 0 && errno != EINTR)
            break;

        if (ret > 0 && (fds[0].revents & POLLIN))
            ReadCommands(m, ctl, fifo_buf, &fifo_len, 1);
        if (ret > 0 && m->interactive && (fds[1].revents & (POLLIN | POLLHUP)))
            ReadCommands(m, STDIN_FILENO, stdin_buf, &stdin_len, 0);

        if (NowMs() >= next_sample) {
            int changed = BackupSample(&m->backup);
            if (changed > 0) {
                printf("sample %d: %d file(s) changed\n", m->backup.sample, changed);
                fflush(stdout);
            }
            next_sample = NowMs() + m->period_ms;
        }
    }

    close(ctl);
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
    char ctl_path[PATH_MAX], reply_path[PATH_MAX];
    snprintf(ctl_path, sizeof(ctl_path), "%s/control.fifo", data_dir);
    snprintf(reply_path, sizeof(reply_path), "%s/reply.fifo", data_dir);

    int ctl = open(ctl_path, O_WRONLY | O_NONBLOCK);
    if (ctl < 0) {
        fprintf(stderr, "daemon is not running (no %s)\n", ctl_path);
        return 1;
    }

    char line[LINE_SIZE];
    int len = snprintf(line, sizeof(line), "%s\n", command);
    if (write(ctl, line, len) != len) {
        perror("write");
        close(ctl);
        return 1;
    }
    close(ctl);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = OnAlarm;
    sigaction(SIGALRM, &sa, NULL);
    alarm(3);
    int reply = open(reply_path, O_RDONLY);
    alarm(0);
    if (reply < 0) {
        fprintf(stderr, "no answer from daemon\n");
        return 1;
    }

    char buf[4096];
    ssize_t n;
    while ((n = read(reply, buf, sizeof(buf))) > 0)
        fwrite(buf, 1, n, stdout);
    close(reply);
    return 0;
}
