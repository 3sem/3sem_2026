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

#include "monitor.h"
volatile sig_atomic_t running = 1;
long pid, period = 1000, number = 0;

static void stop(int sig)
{
    (void)sig;
    running = 0;
}

long parse(const char* s)
{
    char* end;
    errno = 0;
    long n = strtol(s, &end, 10);
    return errno || end == s || *end || n <= 0 || n > INT_MAX ? -1 : n;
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
    int result = 0;
    while (running) {
        long long remaining = last + period - millis();
        int ready = poll(fds, 2, remaining > 0 ? (int)remaining : 0);
        if (ready < 0 && errno != EINTR) { perror("poll"); result = 1; break; }
        if (ready > 0) for (int i = 0; i < 2; i++) {
            short events = fds[i].revents;
            const char* channel = i == 0 ? "control.fifo" : "stdin";

            /* poll reports errors even though events requests only POLLIN. */
            if (events & (POLLERR | POLLNVAL)) {
                fprintf(stderr, "%s: %s\n", channel,
                        events & POLLNVAL ? "POLLNVAL" : "POLLERR");
                if (i == 0) { result = 1; running = 0; break; }
                fds[i].fd = -1;
                continue;
            }

            if (!(events & (POLLIN | POLLHUP))) continue;
            char buf[256]; ssize_t len = read(fds[i].fd, buf, sizeof(buf));
            if (len < 0 && errno == EINTR) continue;
            if (len < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)
                && !(events & POLLHUP)) continue;
            if (len <= 0) {
                if (len < 0) perror(channel);
                if (i == 0) {
                    fprintf(stderr, "Control channel closed\n");
                    result = 1; running = 0; break;
                }
                fds[i].fd = -1;
                continue;
            }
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
    return result;
}
