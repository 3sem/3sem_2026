/* Клиент: отправляет одну команду демону backupd и печатает ответ. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void on_alarm(int sig)
{
    (void)sig;
}

int main(int argc, char **argv)
{
    const char *root = "backup";
    char cmd_path[PATH_MAX], reply_path[PATH_MAX];
    char line[PIPE_BUF];
    size_t len = 0;
    int argi = 1;
    int fd;
    struct sigaction sa;

    if (argc >= 3 && strcmp(argv[1], "-o") == 0) {
        root = argv[2];
        argi = 3;
    }
    if (argi >= argc) {
        fprintf(stderr, "использование: backupctl [-o каталог_бэкапов] <команда> [аргументы]\n");
        return 2;
    }
    snprintf(cmd_path, sizeof(cmd_path), "%s/backupd.cmd", root);
    snprintf(reply_path, sizeof(reply_path), "%s/backupd.reply", root);

    for (int i = argi; i < argc; i++) {
        int n = snprintf(line + len, sizeof(line) - len, "%s%s", argv[i], i + 1 < argc ? " " : "\n");
        if (n < 0 || (size_t)n >= sizeof(line) - len) {
            fprintf(stderr, "backupctl: слишком длинная команда\n");
            return 2;
        }
        len += n;
    }

    /* O_NONBLOCK: если демона нет (никто не читает FIFO), получим ENXIO, а не зависнем */
    fd = open(cmd_path, O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "backupctl: демон не запущен (%s: %s)\n", cmd_path, strerror(errno));
        return 1;
    }
    /* запись меньше PIPE_BUF в FIFO атомарна, команды разных клиентов не перемешаются */
    if (write(fd, line, len) != (ssize_t)len) {
        perror("write");
        return 1;
    }
    close(fd);

    /* open на чтение ждёт, пока демон откроет FIFO на запись; больше 5 с не ждём */
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_alarm;
    sigaction(SIGALRM, &sa, NULL);
    alarm(5);
    fd = open(reply_path, O_RDONLY);
    alarm(0);
    if (fd < 0) {
        fprintf(stderr, "backupctl: нет ответа от демона\n");
        return 1;
    }

    for (;;) {
        char buf[4096];
        ssize_t r = read(fd, buf, sizeof(buf));
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        fwrite(buf, 1, r, stdout);
    }
    close(fd);
    return 0;
}
