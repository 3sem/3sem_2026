#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef PROC_ROOT
#define PROC_ROOT "/proc"
#endif

static volatile sig_atomic_t stopping;
static int server = -1, lockfd = -1, owned_socket, last_error;
static long target, period = 1000;
static unsigned long sample;
static char session[80];

static void fail(const char *s) { perror(s); exit(1); }
static void stop(int sig) { (void)sig; stopping = 1; }
static double now(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) fail("clock_gettime");
    return t.tv_sec + t.tv_nsec / 1e9;
}

static long number(const char *s)
{
    char *end;
    errno = 0;
    long n = strtol(s, &end, 10);
    return errno || !*s || *end || n < 0 ? -1 : n;
}

static int copy(const char *path, FILE *out)
{
    FILE *in = fopen(path, "r");
    if (!in) return -1;
    char buf[8192]; size_t n;
    int error = 0;
    while ((n = fread(buf, 1, sizeof(buf), in)))
        if (fwrite(buf, 1, n, out) != n) { error = 1; break; }
    if (ferror(in)) error = 1;
    int saved = errno;
    fclose(in);
    errno = saved;
    return error ? -1 : 0;
}

static int copy_file(const char *from, const char *to)
{
    FILE *out = fopen(to, "w");
    if (!out) return -1;
    int result = copy(from, out);
    if (fclose(out)) result = -1;
    return result;
}

static int run(char *const args[], int output)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (!pid) {
        if (dup2(output, STDOUT_FILENO) < 0) _exit(126);
        execvp(args[0], args);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void stamp(FILE *f, unsigned long n)
{
    struct timespec t; struct tm utc; char text[32];
    clock_gettime(CLOCK_REALTIME, &t);
    gmtime_r(&t.tv_sec, &utc);
    strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S", &utc);
    fprintf(f, "%lu\t%s.%09ldZ\n", n, text, t.tv_nsec);
}

static int begin(long pid)
{
    char proc[128], folder[80], initial[128], current[128], index[128];
    snprintf(proc, sizeof(proc), PROC_ROOT "/%ld/maps", pid);
    snprintf(folder, sizeof(folder), "pid-%ld-XXXXXX", pid);
    if (!mkdtemp(folder)) return -1;
    snprintf(initial, sizeof(initial), "%s/initial.maps", folder);
    snprintf(current, sizeof(current), "%s/current.maps", folder);
    snprintf(index, sizeof(index), "%s/timeline.tsv", folder);
    if (copy_file(proc, initial) || copy_file(initial, current)) goto bad;
    FILE *f = fopen(index, "w");
    if (!f) goto bad;
    stamp(f, 0);
    if (fclose(f)) goto bad;
    strcpy(session, folder); target = pid; sample = 0; last_error = 0;
    return 0;
bad: {
    int saved = errno;
    unlink(initial); unlink(current); unlink(index); rmdir(folder);
    errno = saved; return -1;
}
}

static int take_sample(void)
{
    char proc[128], current[128], next[128], delta[128], index[128];
    snprintf(proc, sizeof(proc), PROC_ROOT "/%ld/maps", target);
    snprintf(current, sizeof(current), "%s/current.maps", session);
    snprintf(next, sizeof(next), "%s/next.maps", session);
    snprintf(delta, sizeof(delta), "%s/%08lu.diff", session, sample + 1);
    snprintf(index, sizeof(index), "%s/timeline.tsv", session);
    if (copy_file(proc, next)) { unlink(next); return -1; }
    int fd = open(delta, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) { unlink(next); return -1; }
    char *args[] = {"diff", "-U0", "-L", "maps", "-L", "maps", current, next, NULL};
    int result = run(args, fd);
    int closed = close(fd);
    if ((result != 0 && result != 1) || closed) {
        unlink(next); unlink(delta); errno = EIO; return -1;
    }
    /* Даже при отсутствии изменений сохраняем пустой diff и время семпла. */
    if (rename(next, current)) { unlink(next); unlink(delta); return -1; }
    ++sample;
    FILE *f = fopen(index, "a");
    if (!f) fail("timeline");
    stamp(f, sample);
    if (fclose(f)) fail("timeline write");
    return 0;
}

static void command(char *line, FILE *out)
{
    char op[20], a[32], b[32], extra;
    int n = sscanf(line, "%19s %31s %31s %c", op, a, b, &extra);
    if (n == 1 && !strcmp(op, "status")) {
        fprintf(out, "pid=%ld period_ms=%ld sample=%lu session=%s error=%d\n",
                target, period, sample, session, last_error);
    } else if (n == 2 && !strcmp(op, "period") && number(a) >= 10 && number(a) <= 3600000) {
        period = number(a); fprintf(out, "OK period_ms=%ld\n", period);
    } else if (n == 2 && !strcmp(op, "pid") && number(a) > 0 && number(a) <= INT_MAX) {
        if (begin(number(a))) fprintf(out, "ERR %s\n", strerror(errno));
        else fprintf(out, "OK session=%s\n", session);
    } else if (n == 1 && !strcmp(op, "now")) {
        if (take_sample()) { last_error = errno; fprintf(out, "ERR %s\n", strerror(errno)); }
        else { last_error = 0; fprintf(out, "OK sample=%lu\n", sample); }
    } else if (n >= 1 && n <= 3 && !strcmp(op, "diff")) {
        long count = n >= 2 ? number(a) : 1, back = n == 3 ? number(b) : 0;
        if (count < 1 || back < 0 || (unsigned long)back > sample ||
            (unsigned long)count > sample - (unsigned long)back) {
            fputs("ERR unavailable sample range\n", out); return;
        }
        unsigned long end = sample - (unsigned long)back;
        for (unsigned long i = end - (unsigned long)count + 1; i <= end; ++i) {
            char path[128];
            snprintf(path, sizeof(path), "%s/%08lu.diff", session, i);
            fprintf(out, "--- sample %lu ---\n", i);
            if (copy(path, out)) break;
        }
    } else if (n == 1 && !strcmp(op, "quit")) {
        stopping = 1; fputs("OK stopped\n", out);
    } else fputs("Commands: status | period MS | pid PID | now | diff [COUNT [BACK]] | quit\n", out);
    fflush(out);
}

static void cleanup(void)
{
    if (server >= 0) close(server);
    if (owned_socket) { unlink("control.sock"); unlink("monitor.pid"); }
    if (lockfd >= 0) close(lockfd);
}

static int control(const char *dir, const char *text)
{
    if (strchr(text, '\n') || strlen(text) > 200) return 1;
    if (chdir(dir)) fail("storage directory");
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) fail("socket");
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    strcpy(addr.sun_path, "control.sock");
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr))) fail("connect");
    char request[256];
    int size = snprintf(request, sizeof(request), "%s\n", text);
    if (write(fd, request, (size_t)size) != size) fail("command write");
    shutdown(fd, SHUT_WR);
    FILE *f = fdopen(fd, "r");
    if (!f) fail("fdopen");
    char buf[8192]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f))) fwrite(buf, 1, n, stdout);
    int error = ferror(f); fclose(f);
    return error != 0;
}

static int restore(const char *dir, long last, const char *output)
{
    if (last < 0) return 1;
    char path[PATH_MAX];
    int fd = open(output, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) fail("new output");
    FILE *out = fdopen(fd, "w");
    if (!out) fail("fdopen");
    if (snprintf(path, sizeof(path), "%s/initial.maps", dir) >= (int)sizeof(path)) fail("path");
    int error = copy(path, out);
    if (fclose(out)) error = -1;
    int nullfd = open("/dev/null", O_WRONLY);
    if (nullfd < 0) error = -1;
    for (long i = 1; !error && i <= last; ++i) {
        struct stat st;
        if (snprintf(path, sizeof(path), "%s/%08ld.diff", dir, i) >= (int)sizeof(path) || stat(path, &st)) { error = -1; break; }
        if (!st.st_size) continue;
        char *args[] = {"patch", "-s", "-f", (char *)output, path, NULL};
        if (run(args, nullfd)) error = -1;
    }
    if (nullfd >= 0) close(nullfd);
    if (error) { unlink(output); fputs("Restore failed\n", stderr); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    if (argc == 4 && !strcmp(argv[1], "-c")) return control(argv[2], argv[3]);
    if (argc == 5 && !strcmp(argv[1], "-r")) return restore(argv[2], number(argv[3]), argv[4]);
    int daemon = argc > 1 && !strcmp(argv[1], "-d");
    int first = argc > 1 && (!strcmp(argv[1], "-i") || daemon) ? 2 : 1;
    if (argc < first + 2 || argc > first + 3 || number(argv[first]) <= 0 || number(argv[first]) > INT_MAX) {
        fprintf(stderr, "Usage: %s [-i|-d] PID storage [MS]\n       %s -c storage 'command'\n       %s -r session sample new_output\n", argv[0], argv[0], argv[0]); return 1;
    }
    if (argc == first + 3) period = number(argv[first + 2]);
    if (period < 10 || period > 3600000) { fputs("Period: 10..3600000 ms\n", stderr); return 1; }
    if (daemon) {
        long maxfd = sysconf(_SC_OPEN_MAX);
        for (int fd = 3; fd < maxfd; ++fd) close(fd);
    }
    umask(0077);
    if (mkdir(argv[first + 1], 0700) && errno != EEXIST) fail("mkdir");
    if (chdir(argv[first + 1])) fail("chdir");
    lockfd = open(".lock", O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lockfd < 0 || flock(lockfd, LOCK_EX | LOCK_NB)) fail("another monitor is running");
    atexit(cleanup);
    if (begin(number(argv[first]))) fail("read /proc/PID/maps");
    server = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server < 0) fail("socket");
    fcntl(server, F_SETFD, FD_CLOEXEC);
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    strcpy(addr.sun_path, "control.sock");
    struct stat st;
    if (!lstat(addr.sun_path, &st)) {
        if (!S_ISSOCK(st.st_mode)) { errno = EEXIST; fail("control.sock"); }
        if (unlink(addr.sun_path)) fail("old socket");
    }
    if (bind(server, (struct sockaddr *)&addr, sizeof(addr))) fail("bind");
    owned_socket = 1;
    if (listen(server, 4)) fail("listen");
    if (daemon) {
        pid_t pid = fork();
        if (pid < 0) fail("fork");
        if (pid > 0) { int status; waitpid(pid, &status, 0); _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 1); }
        if (setsid() < 0) fail("setsid");
        pid = fork();
        if (pid < 0) fail("fork");
        if (pid > 0) _exit(0);
        int in = open("/dev/null", O_RDONLY), log = open("monitor.log", O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (in < 0 || log < 0 || dup2(in, 0) < 0 || dup2(log, 1) < 0 || dup2(log, 2) < 0) fail("stdio");
        close(in); close(log);
    }
    struct sigaction sa = {.sa_handler = stop};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    signal(SIGHUP, SIG_IGN); signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN); signal(SIGTTIN, SIG_IGN); signal(SIGTTOU, SIG_IGN);
    FILE *pidfile = fopen("monitor.pid", "w");
    if (!pidfile) fail("pidfile");
    fprintf(pidfile, "%ld\n", (long)getpid());
    if (fclose(pidfile)) fail("pidfile write");
    printf("READY pid=%ld session=%s\n", (long)getpid(), session); fflush(stdout);
    int input = !daemon;
    double deadline = now() + period / 1000.0;
    while (!stopping) {
        double remaining = (deadline - now()) * 1000.0;
        int timeout = remaining > 0 ? (int)remaining + 1 : 0;
        struct pollfd fds[] = {{server, POLLIN, 0}, {input ? 0 : -1, POLLIN, 0}};
        int ready = poll(fds, 2, timeout);
        if (ready < 0 && errno != EINTR) fail("poll");
        long old_period = period;
        if (ready > 0 && (fds[0].revents & POLLIN)) {
            int fd = accept(server, NULL, NULL);
            if (fd >= 0) {
                fcntl(fd, F_SETFD, FD_CLOEXEC);
                struct timeval limit = {2, 0};
                setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
                setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
                char line[256]; size_t used = 0;
                while (used < sizeof(line) - 1) {
                    ssize_t got = read(fd, line + used, 1);
                    if (got != 1 || line[used++] == '\n') break;
                }
                line[used] = 0;
                FILE *io = fdopen(fd, "w");
                if (io) { if (used && line[used - 1] == '\n') command(line, io); fclose(io); }
                else close(fd);
            }
        }
        if (ready > 0 && (fds[1].revents & (POLLIN | POLLHUP))) {
            char line[256];
            if (fgets(line, sizeof(line), stdin)) command(line, stdout);
            else input = 0;
        }
        if (old_period != period) deadline = now() + period / 1000.0;
        if (!stopping && now() >= deadline) {
            if (take_sample()) {
                if (!last_error) fprintf(stderr, "Sample failed: %s\n", strerror(errno));
                last_error = errno;
            } else last_error = 0;
            deadline += period / 1000.0;
            if (deadline < now()) deadline = now() + period / 1000.0;
        }
    }
    return 0;
}
