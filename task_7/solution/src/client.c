/* Клиент: регистрируется на сервере и скачивает файлы командой GET. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

static char tx_path[64], rx_path[64];

static void cleanup(void)
{
    unlink(tx_path);
    unlink(rx_path);
}

static void die(const char *what)
{
    perror(what);
    exit(1);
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

/* Строка ответа читается по байту, чтобы не захватить начало файла. */
static int read_line(int fd, char *buf, size_t size)
{
    size_t n = 0;

    while (n + 1 < size) {
        ssize_t r = read(fd, buf + n, 1);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return -1;
        if (buf[n] == '\n')
            break;
        n++;
    }
    buf[n] = '\0';
    return 0;
}

static double now_sec(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int download(int tx, int rx, const char *name, const char *outdir)
{
    char line[MAX_LINE], path[PATH_MAX];
    char *buf;
    long long size, left;
    double t0 = now_sec();
    int out;

    snprintf(line, sizeof(line), "GET %s\n", name);
    if (write_all(tx, line, strlen(line)) < 0)
        die("write tx");
    if (read_line(rx, line, sizeof(line)) < 0)
        die("read rx");
    if (sscanf(line, "OK %lld", &size) != 1) {
        fprintf(stderr, "%s: сервер ответил: %s\n", name, line);
        return -1;
    }

    snprintf(path, sizeof(path), "%s/%s", outdir, name);
    out = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0)
        die(path);
    buf = malloc(CHUNK);
    if (buf == NULL)
        die("malloc");

    for (left = size; left > 0;) {
        ssize_t r = read(rx, buf, left < CHUNK ? left : CHUNK);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            die("read rx");
        if (write_all(out, buf, r) < 0)
            die("write");
        left -= r;
    }
    free(buf);
    close(out);
    printf("pid %d: %s, %lld байт за %.3f с\n", getpid(), name, size, now_sec() - t0);
    return 0;
}

int main(int argc, char **argv)
{
    const char *outdir = "downloads";
    char line[MAX_LINE];
    int argi = 1, reg, tx, rx, rc = 0;

    if (argc >= 3 && strcmp(argv[1], "-o") == 0) {
        outdir = argv[2];
        argi = 3;
    }
    if (argi >= argc) {
        fprintf(stderr, "использование: client [-o каталог] <файл> [файл ...]\n");
        fprintf(stderr, "файлы на сервере:");
        for (size_t i = 0; i < FILE_COUNT; i++)
            fprintf(stderr, " %s", FILE_LIST[i]);
        fprintf(stderr, "\n");
        return 2;
    }
    if (mkdir(outdir, 0755) < 0 && errno != EEXIST)
        die(outdir);

    snprintf(tx_path, sizeof(tx_path), "/tmp/fcl_%d.tx", getpid());
    snprintf(rx_path, sizeof(rx_path), "/tmp/fcl_%d.rx", getpid());
    if (mkfifo(tx_path, 0600) < 0 || mkfifo(rx_path, 0600) < 0)
        die("mkfifo");
    atexit(cleanup);

    /* O_NONBLOCK: если сервера нет, open сразу вернёт ENXIO вместо вечного ожидания */
    reg = open(REGISTER_FIFO, O_WRONLY | O_NONBLOCK);
    if (reg < 0) {
        fprintf(stderr, "сервер не запущен (%s: %s)\n", REGISTER_FIFO, strerror(errno));
        return 1;
    }
    snprintf(line, sizeof(line), "REGISTER %s %s\n", tx_path, rx_path);
    /* меньше PIPE_BUF - запись атомарна, регистрации разных клиентов не перемешаются */
    if (write_all(reg, line, strlen(line)) < 0)
        die("write register");
    close(reg);

    /* open ждёт, пока сервер откроет наш rx у себя */
    rx = open(rx_path, O_RDONLY);
    if (rx < 0)
        die(rx_path);
    if (read_line(rx, line, sizeof(line)) < 0 || strcmp(line, "ACK") != 0) {
        fprintf(stderr, "регистрация не удалась: %s\n", line);
        return 1;
    }
    tx = open(tx_path, O_WRONLY);
    if (tx < 0)
        die(tx_path);

    for (int i = argi; i < argc; i++)
        if (download(tx, rx, argv[i], outdir) < 0)
            rc = 1;

    write_all(tx, "QUIT\n", 5);
    close(tx);
    close(rx);
    return rc;
}
