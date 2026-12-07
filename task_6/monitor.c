#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <poll.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/wait.h>

static volatile sig_atomic_t running = 1;
static long pid, period = 1000, number = 0;

static void stop(int sig)
{
    (void)sig;
    running = 0;
}

static long parse(const char* s)
{
    char* end;
    errno = 0;
    long n = strtol(s, &end, 10);
    return errno || end == s || *end || n <= 0 || n > INT_MAX ? -1 : n;
}

static int snapshot(long target, const char* name)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/%ld/maps", target);
    FILE* in = fopen(path, "r");
    if (!in) { perror(path); return -1; }
    FILE* out = fopen(name, "w");
    if (!out) { perror(name); fclose(in); return -1; }
    char* line = NULL;
    size_t cap = 0;
    int result = 0;
    while (getline(&line, &cap, in) != -1) {
        if (fputs(line, out) == EOF) { result = -1; break; }
    }
    if (ferror(in)) result = -1;
    free(line);
    fclose(in);
    if (fclose(out) == EOF) result = -1;
    if (result) unlink(name);
    return result;
}

static int sample(void)
{
    if (snapshot(pid, "next") == -1) return -1;
    char name[64], stamp[64];
    snprintf(name, sizeof(name), "%06ld.diff", number + 1);
    snprintf(stamp, sizeof(stamp), "%06ld.time", number + 1);
    int fd = open(name, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd == -1) { unlink("next"); return -1; }
    pid_t child = fork();
    if (child == 0) {
        if (dup2(fd, STDOUT_FILENO) == -1) _exit(2);
        close(fd);
        execlp("diff", "diff", "-u", "--label", "maps", "--label", "maps", "previous", "next", (char*)NULL);
        _exit(2);
    }
    close(fd);
    int status = 0;
    pid_t waited = -1;
    if (child > 0) do { waited = waitpid(child, &status, 0); } while (waited == -1 && errno == EINTR);
    if (waited != child || child < 0 || !WIFEXITED(status) || WEXITSTATUS(status) > 1) goto fail;
    FILE* f = fopen(stamp, "w");
    if (!f) goto fail;
    struct timespec now;
    int ok = clock_gettime(CLOCK_REALTIME, &now) == 0;
    if (ok) ok = fprintf(f, "%lld.%03ld PID %ld\n", (long long)now.tv_sec, now.tv_nsec / 1000000, pid) > 0;
    if (fclose(f) == EOF) ok = 0;
    if (!ok || rename("next", "previous") == -1) goto fail;
    number++;
    return 0;
fail:
    unlink(name); unlink(stamp); unlink("next");
    return -1;
}

static void print_file(const char* name)
{
    FILE* f = fopen(name, "r");
    if (!f) { perror(name); return; }
    char buf[4096];
    while (fgets(buf, sizeof(buf), f)) fputs(buf, stdout);
    fclose(f);
}

static void history(long count, long ago)
{
    for (long n = number - ago; n > 0 && count > 0; n--, count--) {
        char name[64];
        printf("Sample %ld: ", n);
        snprintf(name, sizeof(name), "%06ld.time", n); print_file(name);
        snprintf(name, sizeof(name), "%06ld.diff", n); print_file(name);
    }
}

static void command(char* line)
{
    char* cmd = strtok(line, " \t\r\n");
    if (!cmd) return;
    char* arg = strtok(NULL, " \t\r\n");
    char* extra = strtok(NULL, " \t\r\n");
    long n = arg ? parse(arg) : -1;
    if (!strcmp(cmd, "stop") && !arg) running = 0;
    else if (!strcmp(cmd, "diff") && !arg) history(1, 0);
    else if (!strcmp(cmd, "history") && n > 0 && (!extra || !strcmp(extra,"0") || parse(extra)>0) && !strtok(NULL," \t\r\n")) history(n, extra && strcmp(extra,"0") ? parse(extra) : 0);
    else if (!strcmp(cmd, "period") && n > 0 && !extra) period = n;
    else if (!strcmp(cmd, "pid") && n > 0 && !extra) {
        if (snapshot(n, "check") == 0) { unlink("check"); pid = n; }
    } else puts("Commands: diff | history K [AGO] | period MS | pid PID | stop");
}

static long long millis(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int detach(void)
{
    pid_t child = fork();
    if (child < 0) return -1;
    if (child > 0) exit(0);
    if (setsid() == -1) return -1;
    child = fork();
    if (child < 0) return -1;
    if (child > 0) _exit(0);
    int in = open("/dev/null", O_RDONLY);
    int out = open("monitor.log", O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (in < 0 || out < 0) { if(in>=0) close(in); if(out>=0) close(out); return -1; }
    int ok = dup2(in, 0) >= 0 && dup2(out, 1) >= 0 && dup2(out, 2) >= 0;
    close(in); close(out);
    return ok ? 0 : -1;
}

int main(int argc, char** argv)
{
    int daemon = argc == 4 && !strcmp(argv[1], "-d");
    int offset = argc == 4 && (daemon || !strcmp(argv[1], "-i"));
    if (argc != 3 + offset || (pid = parse(argv[1 + offset])) < 0) {
        fprintf(stderr, "Usage: %s [-i|-d] PID NEW_DIRECTORY\n", argv[0]); return 1;
    }
    umask(077);
    if (mkdir(argv[2 + offset], 0700) == -1 || chdir(argv[2 + offset]) == -1) { perror("directory"); return 1; }
    if (snapshot(pid, "initial") == -1) return 1;
    /* Use exactly the same initial state for the first diff. */
    if (link("initial", "previous") == -1 || mkfifo("control.fifo", 0600) == -1) { perror("setup"); return 1; }
    struct sigaction sa = {0};
    sa.sa_handler = stop; sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    if (daemon && detach() == -1) { perror("daemon"); unlink("control.fifo"); return 1; }
    int fd = open("control.fifo", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd == -1) { perror("fifo"); unlink("control.fifo"); return 1; }
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("Monitor PID %ld\n", (long)getpid());
    struct pollfd fds[2] = {{fd, POLLIN, 0}, {daemon ? -1 : 0, POLLIN, 0}};
    char lines[2][256]; size_t used[2] = {0}; int overflow[2] = {0};
    long long last = millis();
    while (running) {
        long long remaining = last + period - millis();
        int ready = poll(fds, 2, remaining > 0 ? (int)remaining : 0);
        if (ready < 0 && errno != EINTR) { perror("poll"); break; }
        if (ready > 0) for (int i = 0; i < 2; i++) {
            if (!(fds[i].revents & (POLLIN | POLLHUP))) continue;
            char buf[256]; ssize_t len = read(fds[i].fd, buf, sizeof(buf));
            if (len == 0 && i == 1) fds[i].fd = -1;
            for (ssize_t j = 0; j < len; j++) {
                if (buf[j] == '\n') {
                    if (!overflow[i]) { lines[i][used[i]] = 0; command(lines[i]); }
                    used[i] = 0; overflow[i] = 0;
                } else if (used[i] < sizeof(lines[i])-1) lines[i][used[i]++] = buf[j];
                else overflow[i] = 1;
            }
        }
        if (running && millis() - last >= period) {
            if (sample() == -1) fprintf(stderr, "Sample failed for PID %ld\n", pid);
            last = millis();
        }
    }
    close(fd); unlink("control.fifo"); unlink("previous");
    return 0;
}
