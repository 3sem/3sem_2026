#define _GNU_SOURCE
#include "maps.h"

#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopped;
static const char help[] =
    "status | diff | history K | show N | pid PID | period MS | stop\n";

static void stop_monitor(int signal_number)
{
    (void)signal_number;
    stopped = 1;
}

static long long milliseconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int positive(const char *text)
{
    if (!text || text[0] < '0' || text[0] > '9')
        return -1;
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (*end || errno || value <= 0 || value > INT_MAX)
        return -1;
    return (int)value;
}

static int endpoint(int server)
{
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    int length = snprintf(address.sun_path + 1, sizeof(address.sun_path) - 1,
                          "kt_maps_%lu", (unsigned long)getuid());
    socklen_t size = offsetof(struct sockaddr_un, sun_path) + 1 + length;
    int descriptor = socket(AF_UNIX, SOCK_STREAM, 0);
    if (descriptor == -1)
        return -1;
    int result = server ? bind(descriptor, (struct sockaddr *)&address, size)
                        : connect(descriptor, (struct sockaddr *)&address, size);
    if (result == -1 || (server && listen(descriptor, 8) == -1)) {
        int error = errno;
        close(descriptor);
        errno = error;
        return -1;
    }
    return descriptor;
}

static int send_command(const char *name, const char *argument)
{
    int descriptor = endpoint(0);
    if (descriptor == -1) {
        perror("connect to monitor");
        return 1;
    }
    if (dprintf(descriptor, "%s %s\n", name, argument) < 0 ||
        shutdown(descriptor, SHUT_WR) == -1) {
        perror("send");
        close(descriptor);
        return 1;
    }
    char buffer[4096];
    ssize_t count;
    while ((count = read(descriptor, buffer, sizeof(buffer))) > 0) {
        if (fwrite(buffer, 1, (size_t)count, stdout) != (size_t)count)
            break;
    }
    close(descriptor);
    return count == 0 ? 0 : 1;
}

static void command(Monitor *monitor, char *line, FILE *output, long long *deadline)
{
    const char *spaces = " \t\r\n";
    char *name = strtok(line, spaces);
    char *argument = strtok(NULL, spaces);
    int value = positive(argument);
    if (!name || strtok(NULL, spaces)) {
        fputs(help, output);
    } else if (!strcmp(name, "status") && !argument) {
        fprintf(output, "monitor=%ld pid=%d period=%d ms sample=%lu\n",
                (long)getpid(), monitor->pid, monitor->period, monitor->number);
    } else if ((!strcmp(name, "diff") && !argument) ||
               (!strcmp(name, "history") && value > 0)) {
        if (history(monitor, argument ? (unsigned long)value : 1, output) < 0)
            fputs("Cannot read history\n", output);
    } else if (!strcmp(name, "show") && value > 0) {
        if (replay(monitor->log, (unsigned long)value, output) < 0)
            fputs("Sample not found or damaged\n", output);
    } else if (!strcmp(name, "period") && value > 0) {
        monitor->period = value;
        *deadline = milliseconds() + value;
        fprintf(output, "period=%d ms\n", value);
    } else if (!strcmp(name, "pid") && value > 0) {
        int result = sample(monitor, value, 1);
        if (result < 0) {
            fprintf(output, "Cannot change PID: %s\n", strerror(errno));
            if (result == -2)
                stopped = 1;
        } else {
            *deadline = milliseconds() + monitor->period;
            fprintf(output, "pid=%d\n", value);
        }
    } else if (!strcmp(name, "stop") && !argument) {
        stopped = 1;
        fputs("Stopped\n", output);
    } else {
        fputs(help, output);
    }
    fflush(output);
}

static int accept_client(int listener)
{
    int client = accept(listener, NULL, NULL);
    if (client == -1)
        return -1;
    struct ucred peer;
    socklen_t length = sizeof(peer);
    struct timeval limit = {.tv_sec = 1};
    if (getsockopt(client, SOL_SOCKET, SO_PEERCRED, &peer, &length) < 0 ||
        peer.uid != getuid() ||
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit)) < 0 ||
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit)) < 0) {
        close(client);
        return -1;
    }
    return client;
}

static int run(Monitor *monitor, int listener, int background)
{
    struct pollfd channels[] = {
        {listener, POLLIN, 0},
        {background ? -1 : STDIN_FILENO, POLLIN, 0},
        {-1, POLLIN, 0}
    };
    char request[128];
    size_t used = 0;
    long long client_deadline = 0;
    int status = 0;
    if (!background) {
        setvbuf(stdin, NULL, _IONBF, 0);
        if (isatty(STDIN_FILENO))
            fputs(help, stdout);
    }
    long long deadline = milliseconds() + monitor->period;
    while (!stopped) {
        if (channels[2].fd >= 0 && milliseconds() >= client_deadline) {
            close(channels[2].fd);
            channels[2].fd = -1;
        }
        long long remaining = deadline - milliseconds();
        if (remaining <= 0) {
            if (sample(monitor, monitor->pid, 0) < 0) {
                status = 1;
                break;
            }
            deadline += monitor->period;
            if (deadline <= milliseconds())
                deadline = milliseconds() + monitor->period;
            continue;
        }
        channels[0].fd = channels[2].fd < 0 ? listener : -1;
        if (channels[2].fd >= 0 && client_deadline - milliseconds() < remaining)
            remaining = client_deadline - milliseconds();
        if (poll(channels, 3, remaining > 0 ? (int)remaining : 0) < 0) {
            if (errno == EINTR)
                continue;
            status = 1;
            break;
        }
        if (channels[0].revents & POLLIN) {
            channels[2].fd = accept_client(listener);
            used = 0;
            client_deadline = milliseconds() + 1000;
        }
        if (channels[2].fd >= 0 && channels[2].revents) {
            int client = channels[2].fd;
            ssize_t count = recv(client, request + used, sizeof(request) - 1 - used,
                                 MSG_DONTWAIT);
            if (count < 0 && (errno == EAGAIN || errno == EINTR))
                continue;
            if (count > 0)
                used += (size_t)count;
            if (used && request[used - 1] == '\n') {
                request[used] = '\0';
                FILE *output = fdopen(client, "w");
                if (output) {
                    command(monitor, request, output, &deadline);
                    fclose(output);
                } else {
                    close(client);
                }
                channels[2].fd = -1;
            } else if (count <= 0 || used == sizeof(request) - 1) {
                close(client);
                channels[2].fd = -1;
            }
        }
        if (!stopped && channels[1].revents) {
            char line[128];
            if (!fgets(line, sizeof(line), stdin))
                break;
            command(monitor, line, stdout, &deadline);
        }
    }
    if (channels[2].fd >= 0)
        close(channels[2].fd);
    return status;
}

static int usage(const char *program)
{
    fprintf(stderr, "Usage: %s [-i|-d] PID [PERIOD_MS [LOG_PATH]]\n"
                    "       %s -c COMMAND [ARG]\n"
                    "       %s -r LOG_PATH [SAMPLE]\n%s", program, program, program, help);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return usage(argv[0]);
    signal(SIGPIPE, SIG_IGN);
    if (!strcmp(argv[1], "-c")) {
        if (argc < 3 || argc > 4)
            return usage(argv[0]);
        return send_command(argv[2], argc == 4 ? argv[3] : "");
    }
    if (!strcmp(argv[1], "-r")) {
        int target = argc == 4 ? positive(argv[3]) : 0;
        if (argc < 3 || argc > 4 || target < 0)
            return usage(argv[0]);
        FILE *log = fopen(argv[2], "r");
        if (!log) {
            perror("open log");
            return 1;
        }
        int result = replay(log, (unsigned long)target, stdout);
        fclose(log);
        if (result < 0)
            fputs("Sample not found or damaged\n", stderr);
        return result < 0;
    }

    int background = !strcmp(argv[1], "-d");
    int first = background || !strcmp(argv[1], "-i") ? 2 : 1;
    if (argc <= first || argc > first + 3)
        return usage(argv[0]);
    int pid = positive(argv[first]);
    int period = argc > first + 1 ? positive(argv[first + 1]) : 1000;
    if (pid < 0 || period < 0)
        return usage(argv[0]);

    umask(077);
    int listener = endpoint(1);
    if (listener == -1) {
        perror("monitor socket");
        return 1;
    }
    char path[80];
    snprintf(path, sizeof(path), "maps-%lld-%ld.log", (long long)time(NULL), (long)getpid());
    const char *name = argc > first + 2 ? argv[first + 2] : path;
    Monitor monitor = {.period = period};
    monitor.log = fopen(name, "w+x");
    if (!monitor.log) {
        perror("create log");
        close(listener);
        return 1;
    }

    struct sigaction action = {.sa_handler = stop_monitor};
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    signal(SIGHUP, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);

    int status = 1;
    if (sample(&monitor, pid, 1) < 0) {
        perror("initial sample");
        unlink(name);
    } else {
        fprintf(stderr, "log=%s\n", name);
        if (background && daemon(0, 0) == -1)
            perror("daemon");
        else
            status = run(&monitor, listener, background);
    }
    free_maps(&monitor.current);
    fclose(monitor.log);
    close(listener);
    return status;
}
