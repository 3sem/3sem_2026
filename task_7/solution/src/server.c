/* Сервер: select() по всем входящим FIFO, каждый файл отдаётся в отдельном потоке. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"

struct client {
    int used;
    int tx;                 /* отсюда читаем команды клиента */
    int rx;                 /* сюда пишем ответы и файлы */
    char buf[MAX_LINE];     /* недочитанный хвост команды */
    size_t len;
    pthread_mutex_t lock;   /* в rx одного клиента в каждый момент пишет один поток */
};

struct job {
    int id;
    int rx;                 /* своя копия дескриптора: поток закроет её сам */
    pthread_mutex_t *lock;
    char name[MAX_LINE];
};

static struct client clients[MAX_CLIENTS];
static const char *files_dir;
static fd_set active;       /* дескрипторы, за которыми следит select */
static int maxfd;
static int reg_fd;
static char reg_buf[MAX_LINE];
static size_t reg_len;
static volatile sig_atomic_t stop_flag;

static void on_stop(int sig)
{
    (void)sig;
    stop_flag = 1;
}

static int write_all(int fd, const void *buf, size_t n)
{
    size_t done = 0;

    while (done < n) {
        ssize_t w = write(fd, (const char *)buf + done, n - done);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        done += w;
    }
    return 0;
}

static void send_line(int fd, const char *line)
{
    write_all(fd, line, strlen(line));
}

static int known_file(const char *name)
{
    for (size_t i = 0; i < FILE_COUNT; i++)
        if (strcmp(FILE_LIST[i], name) == 0)
            return 1;
    return 0;
}

static void *transfer(void *arg)
{
    struct job *job = arg;
    char path[PATH_MAX], hdr[64];
    char *buf = malloc(CHUNK);
    struct stat st;
    int fd = -1;

    pthread_mutex_lock(job->lock);

    snprintf(path, sizeof(path), "%s/%s", files_dir, job->name);
    if (!known_file(job->name) || buf == NULL ||
        (fd = open(path, O_RDONLY | O_CLOEXEC)) < 0 || fstat(fd, &st) < 0) {
        send_line(job->rx, "ERR no such file\n");
        fprintf(stderr, "клиент %d: GET %s - нет такого файла\n", job->id, job->name);
    } else {
        long long left = st.st_size;

        snprintf(hdr, sizeof(hdr), "OK %lld\n", (long long)st.st_size);
        send_line(job->rx, hdr);
        while (left > 0) {
            ssize_t r = read(fd, buf, CHUNK);
            if (r <= 0 || write_all(job->rx, buf, r) < 0)
                break;
            left -= r;
        }
        fprintf(stderr, "клиент %d: %s отдан (%lld байт)\n", job->id, job->name,
                (long long)st.st_size);
    }

    pthread_mutex_unlock(job->lock);
    if (fd >= 0)
        close(fd);
    close(job->rx);
    free(buf);
    free(job);
    return NULL;
}

static void start_transfer(int id, const char *name)
{
    struct job *job = malloc(sizeof(*job));
    pthread_attr_t attr;
    pthread_t tid;

    if (job == NULL)
        return;
    job->id = id;
    job->lock = &clients[id].lock;
    snprintf(job->name, sizeof(job->name), "%s", name);
    /* dup: если клиент уйдёт (QUIT) посреди передачи, основной цикл закроет свой rx,
       а у потока останется рабочий дескриптор, а не чужой переиспользованный номер */
    job->rx = fcntl(clients[id].rx, F_DUPFD_CLOEXEC, 0);
    if (job->rx < 0) {
        free(job);
        return;
    }

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, transfer, job) != 0) {
        close(job->rx);
        free(job);
    }
    pthread_attr_destroy(&attr);
}

static void remove_client(int id)
{
    struct client *c = &clients[id];

    FD_CLR(c->tx, &active);
    close(c->tx);
    close(c->rx);
    if (c->tx == maxfd) {
        maxfd = reg_fd;
        for (int i = 0; i < MAX_CLIENTS; i++)
            if (clients[i].used && i != id && clients[i].tx > maxfd)
                maxfd = clients[i].tx;
    }
    c->used = 0;
    fprintf(stderr, "клиент %d отключился\n", id);
}

static void register_client(char *line)
{
    char *save = NULL;
    char *cmd = strtok_r(line, " ", &save);
    char *tx_path = strtok_r(NULL, " ", &save);
    char *rx_path = strtok_r(NULL, " ", &save);
    int id, tx, rx;

    if (cmd == NULL || strcmp(cmd, "REGISTER") != 0 || tx_path == NULL || rx_path == NULL) {
        fprintf(stderr, "непонятная регистрация: %s\n", line);
        return;
    }

    /* O_RDWR, как требует условие: иначе после закрытия клиентом своего конца
       select будет бесконечно сообщать о EOF на этом дескрипторе */
    rx = open(rx_path, O_RDWR | O_CLOEXEC);
    if (rx < 0) {
        fprintf(stderr, "не открыть %s: %s\n", rx_path, strerror(errno));
        return;
    }
    for (id = 0; id < MAX_CLIENTS && clients[id].used; id++)
        ;
    if (id == MAX_CLIENTS) {
        send_line(rx, "ERR server is full\n");
        close(rx);
        return;
    }
    tx = open(tx_path, O_RDWR | O_CLOEXEC);
    if (tx < 0 || tx >= FD_SETSIZE) {
        send_line(rx, "ERR cannot open tx\n");
        if (tx >= 0)
            close(tx);
        close(rx);
        return;
    }

    clients[id].used = 1;
    clients[id].tx = tx;
    clients[id].rx = rx;
    clients[id].len = 0;
    FD_SET(tx, &active);
    if (tx > maxfd)
        maxfd = tx;

    send_line(rx, "ACK\n");
    fprintf(stderr, "клиент %d зарегистрирован: %s %s\n", id, tx_path, rx_path);
}

static void client_command(int id, char *line)
{
    if (strncmp(line, "GET ", 4) == 0) {
        fprintf(stderr, "клиент %d: GET %s\n", id, line + 4);
        start_transfer(id, line + 4);
    } else if (strcmp(line, "QUIT") == 0) {
        remove_client(id);
    } else {
        send_line(clients[id].rx, "ERR unknown command\n");
    }
}

/*
 * Один read на готовый дескриптор, дальше разбираем все полные строки.
 * id < 0 - общий FIFO регистрации.
 */
static void read_commands(int id)
{
    int fd = id < 0 ? reg_fd : clients[id].tx;
    char *buf = id < 0 ? reg_buf : clients[id].buf;
    size_t *len = id < 0 ? &reg_len : &clients[id].len;
    char *start, *nl;
    ssize_t r;

    r = read(fd, buf + *len, MAX_LINE - 1 - *len);
    if (r <= 0)
        return;
    *len += r;
    buf[*len] = '\0';

    start = buf;
    while ((nl = strchr(start, '\n')) != NULL) {
        *nl = '\0';
        if (id < 0) {
            register_client(start);
        } else {
            client_command(id, start);
            if (!clients[id].used)
                return;     /* был QUIT */
        }
        start = nl + 1;
    }
    *len = buf + *len - start;
    memmove(buf, start, *len);
    if (*len == MAX_LINE - 1)
        *len = 0;           /* строка без '\n' на весь буфер - выбрасываем */
}

int main(int argc, char **argv)
{
    struct sigaction sa;
    struct stat st;

    files_dir = argc > 1 ? argv[1] : "files";

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_stop;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (lstat(REGISTER_FIFO, &st) == 0 && !S_ISFIFO(st.st_mode)) {
        fprintf(stderr, "%s существует и это не FIFO\n", REGISTER_FIFO);
        return 1;
    }
    if (mkfifo(REGISTER_FIFO, 0666) < 0 && errno != EEXIST) {
        perror("mkfifo");
        return 1;
    }
    reg_fd = open(REGISTER_FIFO, O_RDWR | O_CLOEXEC);
    if (reg_fd < 0) {
        perror(REGISTER_FIFO);
        return 1;
    }
    for (int i = 0; i < MAX_CLIENTS; i++)
        pthread_mutex_init(&clients[i].lock, NULL);

    FD_ZERO(&active);
    FD_SET(reg_fd, &active);
    maxfd = reg_fd;
    fprintf(stderr, "сервер запущен, регистрация через %s, файлы из %s\n", REGISTER_FIFO, files_dir);

    while (!stop_flag) {
        /* набор не собираем заново, а копируем готовый: это не системный вызов */
        fd_set ready = active;
        int n = select(maxfd + 1, &ready, NULL, NULL, NULL);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            perror("select");
            break;
        }
        if (FD_ISSET(reg_fd, &ready)) {
            read_commands(-1);
            n--;
        }
        for (int i = 0; i < MAX_CLIENTS && n > 0; i++) {
            if (clients[i].used && FD_ISSET(clients[i].tx, &ready)) {
                read_commands(i);
                n--;
            }
        }
    }

    fprintf(stderr, "сервер остановлен\n");
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].used)
            remove_client(i);
    close(reg_fd);
    unlink(REGISTER_FIFO);
    return 0;
}
