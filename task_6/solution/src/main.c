#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "commands.h"
#include "monitor.h"
#include "util.h"

static volatile sig_atomic_t stop_flag;

static void on_stop(int sig)
{
    (void)sig;
    stop_flag = 1;
}

static void usage(void)
{
    fprintf(stderr,
            "использование: backupd [-d | -i] [-t период_мс] [-o каталог_бэкапов] <pid>\n"
            "  -d  запустить демоном (команды через FIFO, см. backupctl)\n"
            "  -i  интерактивный режим, команды со stdin (по умолчанию)\n");
    exit(2);
}

static void setup_signals(int daemon_mode)
{
    struct sigaction sa;
    /* в демоне сигналы с терминала и от «случайных» kill просто игнорируем */
    int ignored[] = { SIGHUP, SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGUSR1, SIGUSR2 };

    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);
    /* без SA_RESTART: poll должен прерваться, чтобы цикл увидел stop_flag */
    sa.sa_handler = on_stop;
    sigaction(SIGTERM, &sa, NULL);
    if (!daemon_mode)
        sigaction(SIGINT, &sa, NULL);

    signal(SIGPIPE, SIG_IGN);   /* клиент закрыл FIFO ответа - не повод умирать */
    if (daemon_mode)
        for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++)
            signal(ignored[i], SIG_IGN);
}

static void daemonize(void)
{
    pid_t pid;
    int null;

    fflush(NULL);
    pid = fork();
    if (pid < 0) {
        perror("fork");
        exit(1);
    }
    if (pid > 0)
        _exit(0);           /* родитель возвращает терминал пользователю */

    if (setsid() < 0)       /* новая сессия без управляющего терминала */
        _exit(1);
    signal(SIGHUP, SIG_IGN);

    pid = fork();
    if (pid < 0)
        _exit(1);
    if (pid > 0)
        _exit(0);           /* внук не лидер сессии и уже не получит терминал */

    umask(022);
    if (chdir("/") < 0)
        _exit(1);

    null = open("/dev/null", O_RDWR);
    dup2(null, STDIN_FILENO);
    dup2(null, STDOUT_FILENO);
    dup2(null, STDERR_FILENO);
    if (null > STDERR_FILENO)
        close(null);
}

/* Клиент открывает FIFO ответа чуть позже, чем шлёт команду, поэтому несколько попыток. */
static int open_reply(const char *path)
{
    for (int i = 0; i < 100; i++) {
        int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
            return fd;
        }
        if (errno != ENXIO)
            return -1;
        usleep(10000);
    }
    return -1;
}

static int make_fifo(const char *path)
{
    struct stat st;

    if (lstat(path, &st) == 0) {
        if (S_ISFIFO(st.st_mode))
            return 0;
        errno = EEXIST;
        return -1;
    }
    return mkfifo(path, 0600);
}

int main(int argc, char **argv)
{
    int daemon_mode = 0;
    int period_ms = 1000;
    const char *root_arg = "backup";
    char root[PATH_MAX], cmd_path[PATH_MAX + 16], reply_path[PATH_MAX + 16];
    char pid_path[PATH_MAX + 16];
    struct monitor m;
    char line[4096];
    size_t used = 0;
    int in_fd;
    int opt;
    pid_t pid;
    long long next;

    while ((opt = getopt(argc, argv, "dit:o:")) != -1) {
        switch (opt) {
        case 'd': daemon_mode = 1; break;
        case 'i': daemon_mode = 0; break;
        case 't': period_ms = atoi(optarg); break;
        case 'o': root_arg = optarg; break;
        default: usage();
        }
    }
    if (optind != argc - 1 || period_ms < 10)
        usage();
    pid = (pid_t)atoi(argv[optind]);
    if (pid <= 0)
        usage();

    /* всё, что досталось от родителя кроме 0-2, демону не нужно */
    if (daemon_mode)
        close_range(3, ~0U, 0);

    /* после демонизации cwd станет "/", поэтому все пути делаем абсолютными заранее */
    if (mkdir(root_arg, 0755) < 0 && errno != EEXIST) {
        perror(root_arg);
        return 1;
    }
    if (realpath(root_arg, root) == NULL) {
        perror(root_arg);
        return 1;
    }
    snprintf(cmd_path, sizeof(cmd_path), "%s/backupd.cmd", root);
    snprintf(reply_path, sizeof(reply_path), "%s/backupd.reply", root);
    snprintf(pid_path, sizeof(pid_path), "%s/backupd.pid", root);

    if (monitor_init(&m, root) < 0) {
        perror("inotify_init1");
        return 1;
    }
    /* ошибки вроде «нет такого процесса» пользователь увидит ещё в терминале */
    if (monitor_attach(&m, pid, STDERR_FILENO) < 0) {
        monitor_close(&m);
        return 1;
    }

    if (daemon_mode) {
        if (make_fifo(cmd_path) < 0 || make_fifo(reply_path) < 0) {
            perror("mkfifo");
            monitor_close(&m);
            return 1;
        }
        fprintf(stderr, "ухожу в фон, команды: backupctl -o %s <команда>\n", root);
        daemonize();
        log_use_syslog(1);

        FILE *f = fopen(pid_path, "w");
        if (f != NULL) {
            fprintf(f, "%d\n", getpid());
            fclose(f);
        }
        /* O_RDWR: сами держим конец на запись, поэтому read не получит EOF,
           когда очередной клиент закроет FIFO */
        in_fd = open(cmd_path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (in_fd < 0) {
            log_msg("open %s: %s", cmd_path, strerror(errno));
            return 1;
        }
    } else {
        in_fd = STDIN_FILENO;
        printf("интерактивный режим, период %d мс; help - список команд\n", period_ms);
        fflush(stdout);
    }
    setup_signals(daemon_mode);
    log_msg("запущен, период %d мс", period_ms);

    next = now_ms() + period_ms;
    while (!stop_flag) {
        long long wait = next - now_ms();
        struct pollfd p = { .fd = in_fd, .events = POLLIN };
        int r = poll(&p, 1, wait > 0 ? (int)wait : 0);

        if (r < 0 && errno != EINTR) {
            log_msg("poll: %s", strerror(errno));
            break;
        }
        if (r > 0) {
            ssize_t n = read(in_fd, line + used, sizeof(line) - 1 - used);
            if (n == 0)
                break;      /* Ctrl+D в интерактивном режиме */
            if (n > 0) {
                char *start = line, *nl;

                used += n;
                line[used] = '\0';
                while ((nl = strchr(start, '\n')) != NULL) {
                    int old_period = period_ms;
                    int out = daemon_mode ? open_reply(reply_path) : STDOUT_FILENO;

                    *nl = '\0';
                    if (handle_command(start, &m, &period_ms, out >= 0 ? out : -1))
                        stop_flag = 1;
                    if (daemon_mode && out >= 0)
                        close(out);
                    if (period_ms != old_period)
                        next = now_ms() + period_ms;
                    start = nl + 1;
                }
                used = line + used - start;
                memmove(line, start, used);
                if (used == sizeof(line) - 1)
                    used = 0;   /* слишком длинная строка - выбрасываем */
            }
        }
        if (now_ms() >= next) {
            monitor_sample(&m);
            next = now_ms() + period_ms;
        }
    }

    log_msg("остановлен, семплов: %d", m.samples);
    monitor_close(&m);
    if (daemon_mode) {
        close(in_fd);
        unlink(cmd_path);
        unlink(reply_path);
        unlink(pid_path);
    }
    log_close();
    return 0;
}
