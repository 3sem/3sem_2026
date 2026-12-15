/*
 * Задание 6, вариант 2. Проверка на Linux. Нужны diff и patch.
 * Сборка: gcc -std=c11 -O2 -Wall -Wextra monitor.c -o monitor
 *
 * Интерактивно: ./monitor -i "$$" samples 500
 * В терминале монитора введите history 3, затем quit.
 *
 * В фоне: ./monitor -d "$$" samples-daemon 500
 * Через пару секунд выполните:
 *   printf 'history 3\n' > samples-daemon/control
 *   cat samples-daemon/monitor.log
 *   printf 'quit\n' > samples-daemon/control
 *
 * Показать последнюю восстановленную карту: ./monitor replay samples
 * Вместо $$ можно указать PID нужного процесса. Папка должна быть новой.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef PROC_ROOT
#define PROC_ROOT "/proc"
#endif

static volatile sig_atomic_t stopped;
static int pid, period = 1000, samples;
static const char *previous = ".previous", *current = ".current";

static void stop(int sig)
{
    (void)sig;
    stopped = 1;
}

static int64_t now_ms(void)
{
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) < 0) {
        perror("clock_gettime");
        exit(1);
    }
    return (int64_t)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

static int number(const char *text, int minimum)
{
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || *end || end == text || value < minimum || value > INT_MAX)
        return -1;
    return (int)value;
}

static int sample(int target, int periodic)
{
    char path[sizeof(PROC_ROOT) + 32], name[32];
    snprintf(path, sizeof(path), "%s/%d/maps", PROC_ROOT, target);
    FILE *input = fopen(path, "r");
    FILE *output = fopen(current, "w");
    int unavailable = input == NULL;
    if (!output) {
        if (input)
            fclose(input);
        return -1;
    }

    char *line = NULL;
    size_t capacity = 0;
    if (input) {
        while (getline(&line, &capacity, input) >= 0) {
            /* После пяти полей начинается имя, в котором возможны пробелы. */
            char *name_start = line;
            for (int field = 0; field < 5; ++field) {
                name_start += strspn(name_start, " \t");
                name_start += strcspn(name_start, " \t\n");
            }
            name_start += strspn(name_start, " \t");
            if (*name_start && *name_start != '\n')
                fputs(line, output);
        }
        unavailable = !feof(input) || ferror(input);
        fclose(input);
    }
    free(line);
    if (fclose(output) == EOF || (unavailable && !periodic))
        return -1;

    output = fopen(".pending", "w");
    if (!output)
        return -1;
    fprintf(output, "# time=%lld pid=%d unavailable=%d\n",
            (long long)time(NULL), target, unavailable);
    if (fclose(output) == EOF)
        return -1;

    if (!unavailable) {
        char command[96];
        snprintf(command, sizeof(command), "diff -U0 %s %s >> .pending", previous, current);
        int status = system(command);
        if (status < 0 || !WIFEXITED(status) || WEXITSTATUS(status) > 1)
            return -1;
    }
    snprintf(name, sizeof(name), "%09d.diff", samples);
    if (rename(".pending", name) < 0)
        return -1;
    /* После публикации диффа меняем роли снимков только в памяти. */
    if (!unavailable) {
        const char *old = previous;
        previous = current;
        current = old;
    }
    ++samples;
    pid = target;
    return 0;
}

static int show(int index)
{
    char name[32], buffer[4096];
    snprintf(name, sizeof(name), "%09d.diff", index);
    FILE *input = fopen(name, "r");
    if (!input)
        return -1;
    printf("=== %s ===\n", name);
    while (fgets(buffer, sizeof(buffer), input))
        fputs(buffer, stdout);
    int failed = ferror(input);
    fclose(input);
    return failed ? -1 : 0;
}

static int replay(const char *directory, int target)
{
    if (chdir(directory) < 0)
        return 1;
    char temporary[] = ".replay.XXXXXX";
    int fd = mkstemp(temporary);
    if (fd < 0)
        return 1;
    close(fd);
    int done = 0, failed = 0;
    for (int i = 0; target < 0 || i <= target; ++i) {
        char name[32], command[128], header[128];
        snprintf(name, sizeof(name), "%09d.diff", i);
        FILE *input = fopen(name, "r");
        if (!input) {
            failed = target >= 0 || errno != ENOENT;
            break;
        }
        int valid = fgets(header, sizeof(header), input) && strncmp(header, "# time=", 7) == 0;
        int patch_needed = fgetc(input) != EOF;
        failed = !valid || ferror(input);
        fclose(input);
        if (!failed && patch_needed) {
            /* Имена здесь состоят только из фиксированного префикса и цифр/букв. */
            snprintf(command, sizeof(command), "patch -sf -r - %s < %s", temporary, name);
            failed = system(command) != 0;
        }
        if (failed)
            break;
        ++done;
    }
    FILE *input = fopen(temporary, "r");
    if (done && !failed && input) {
        char buffer[4096];
        while (fgets(buffer, sizeof(buffer), input))
            fputs(buffer, stdout);
        failed = ferror(input) || fflush(stdout) == EOF;
    } else {
        fputs("Cannot restore sample\n", stderr);
        failed = 1;
    }
    if (input)
        fclose(input);
    unlink(temporary);
    return failed;
}

static void command(char *line, int64_t *next)
{
    char verb[16], arg[32], extra;
    int fields = sscanf(line, "%15s %31s %c", verb, arg, &extra);
    int value = fields == 2 ? number(arg, 1) : -1;
    if (fields < 1)
        return;
    if (!strcmp(verb, "quit") && fields == 1) {
        stopped = 1;
    } else if (!strcmp(verb, "diff") && fields == 1) {
        if (show(samples - 1) < 0)
            perror("diff");
    } else if (!strcmp(verb, "history") && value > 0) {
        for (int i = value < samples ? samples - value : 0; i < samples && !stopped; ++i)
            if (show(i) < 0)
                perror("history");
    } else if (!strcmp(verb, "period") && value > 0) {
        period = value;
        *next = now_ms() + period;
    } else if (!strcmp(verb, "pid") && value > 0) {
        if (sample(value, 0) < 0)
            fputs("Cannot read maps or save sample\n", stderr);
        else
            *next = now_ms() + period;
    } else {
        puts("Commands: period MS | pid PID | diff | history K | quit");
    }
    fflush(stdout);
}

static int run(int fifo, int daemon_mode)
{
    struct pollfd fds[] = {{fifo, POLLIN, 0}, {daemon_mode ? -1 : 0, POLLIN, 0}};
    char lines[2][128];
    size_t lengths[2] = {0};
    int64_t next = now_ms() + period;
    while (!stopped) {
        int64_t left = next - now_ms();
        if (left <= 0) {
            if (sample(pid, 1) < 0)
                return 1;
            next += period;
            if (next <= now_ms())
                next = now_ms() + period;
            continue;
        }
        if (poll(fds, 2, left < 250 ? (int)left : 250) < 0) {
            if (errno == EINTR)
                continue;
            return 1;
        }
        for (int i = 0; i < 2; ++i) {
            if (!fds[i].revents)
                continue;
            char data[256];
            ssize_t count = read(fds[i].fd, data, sizeof(data));
            if (!count)
                fds[i].fd = -1;
            if (count < 0 && errno != EINTR && errno != EAGAIN)
                return 1;
            for (ssize_t j = 0; j < count && !stopped; ++j) {
                if (data[j] == '\n') {
                    if (lengths[i] < sizeof(lines[i])) {
                        lines[i][lengths[i]] = '\0';
                        command(lines[i], &next);
                    }
                    lengths[i] = 0;
                } else if (lengths[i] < sizeof(lines[i])) {
                    if (data[j] && lengths[i] < sizeof(lines[i]) - 1)
                        lines[i][lengths[i]++] = data[j];
                    else
                        lengths[i] = sizeof(lines[i]);
                }
            }
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "replay")) {
        int target = argc == 4 ? number(argv[3], 0) : -1;
        return argc == 4 && target < 0 ? 1 : replay(argv[2], target);
    }

    int first = 1, daemon_mode = 0;
    if (argc > 1 && (!strcmp(argv[1], "-i") || !strcmp(argv[1], "-d"))) {
        daemon_mode = !strcmp(argv[1], "-d");
        ++first;
    }
    if (argc - first < 2 || argc - first > 3 ||
        (pid = number(argv[first], 1)) < 0 ||
        (argc - first == 3 && (period = number(argv[first + 2], 1)) < 0)) {
        fprintf(stderr, "Usage: %s [-i|-d] PID NEW_DIRECTORY [PERIOD_MS]\n", argv[0]);
        return 1;
    }

    umask(077);
    if (mkdir(argv[first + 1], 0700) < 0 || chdir(argv[first + 1]) < 0) {
        perror("output directory");
        return 1;
    }
    int baseline = open(previous, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (baseline < 0)
        return 1;
    close(baseline);

    int fifo = -1, writer = -1, result = 1;
    struct sigaction action = {.sa_handler = stop};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0)
        goto cleanup;
    if (sample(pid, 0) < 0) {
        fputs("Cannot read /proc/PID/maps or save initial sample\n", stderr);
        goto cleanup;
    }
    if (mkfifo("control", 0600) < 0 ||
        (fifo = open("control", O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0 ||
        (writer = open("control", O_WRONLY | O_NONBLOCK | O_CLOEXEC)) < 0) {
        perror("control");
        goto cleanup;
    }
    if (daemon_mode) {
        signal(SIGHUP, SIG_IGN);
        pid_t child = fork();
        if (child < 0) {
            perror("fork");
            goto cleanup;
        }
        if (child > 0) {
            printf("Daemon PID: %ld\n", (long)child);
            return 0;
        }
        if (setsid() < 0 || !freopen("/dev/null", "r", stdin) ||
            !freopen("monitor.log", "a", stdout) || dup2(STDOUT_FILENO, STDERR_FILENO) < 0)
            goto cleanup;
    }
    printf("Ready, monitor PID: %ld\n", (long)getpid());
    fflush(stdout);
    result = run(fifo, daemon_mode);
cleanup:
    if (fifo >= 0)
        close(fifo);
    if (writer >= 0)
        close(writer);
    unlink("control");
    unlink(".previous");
    unlink(".current");
    unlink(".pending");
    return result;
}
