/* Клиент: находит серверы broadcast-ом, раздаёт им части задачи по TCP и собирает ответ. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

#define MAX_SERVERS 256

struct server {
    struct sockaddr_in addr;    /* IP из ответа на broadcast + TCP-порт из сообщения */
    long long points;
    int sock;
};

static void die(const char *what)
{
    perror(what);
    exit(1);
}

static double now_sec(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int read_line(int fd, char *buf, size_t size)
{
    size_t n = 0;

    while (n + 1 < size) {
        ssize_t r = recv(fd, buf + n, size - 1 - n, 0);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return -1;
        n += r;
        buf[n] = '\0';
        if (strchr(buf, '\n') != NULL)
            return 0;
    }
    return -1;
}

/* Рассылаем MC_DISCOVER и wait_ms собираем ответы MC_HERE <порт> в список адресов. */
static int discover(const char *bcast, int wait_ms, struct server *list)
{
    int sock, one = 1, count = 0;
    struct sockaddr_in to;
    double deadline;

    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
        die("socket udp");
    /* без SO_BROADCAST ядро не даст отправить на широковещательный адрес */
    if (setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one)) < 0)
        die("SO_BROADCAST");

    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(DISCOVERY_PORT);
    if (inet_pton(AF_INET, bcast, &to.sin_addr) != 1) {
        fprintf(stderr, "плохой адрес: %s\n", bcast);
        exit(2);
    }
    if (sendto(sock, MSG_DISCOVER, strlen(MSG_DISCOVER), 0, (struct sockaddr *)&to, sizeof(to)) < 0)
        die("sendto broadcast");

    deadline = now_sec() + wait_ms / 1000.0;
    while (count < MAX_SERVERS) {
        int left = (int)((deadline - now_sec()) * 1000);
        struct pollfd p = { sock, POLLIN, 0 };
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        char msg[64];
        int port;
        ssize_t r;

        if (left <= 0 || poll(&p, 1, left) <= 0)
            break;
        r = recvfrom(sock, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&from, &flen);
        if (r <= 0)
            continue;
        msg[r] = '\0';
        if (sscanf(msg, MSG_HERE " %d", &port) != 1)
            continue;

        from.sin_port = htons(port);
        int dup = 0;
        for (int i = 0; i < count; i++)
            if (list[i].addr.sin_addr.s_addr == from.sin_addr.s_addr &&
                list[i].addr.sin_port == from.sin_port)
                dup = 1;
        if (!dup)
            list[count++].addr = from;
    }
    close(sock);
    return count;
}

int main(int argc, char **argv)
{
    const char *bcast = "255.255.255.255";
    int wait_ms = 500;
    long long npoints, total_hits = 0;
    struct server servers[MAX_SERVERS];
    int count, opt;
    unsigned int seed = (unsigned int)time(NULL);
    double t0, t1, integral, exact;

    while ((opt = getopt(argc, argv, "b:w:")) != -1) {
        switch (opt) {
        case 'b': bcast = optarg; break;
        case 'w': wait_ms = atoi(optarg); break;
        default: goto usage;
        }
    }
    if (optind != argc - 1 || (npoints = atoll(argv[optind])) <= 0)
        goto usage;

    count = discover(bcast, wait_ms, servers);
    if (count == 0) {
        fprintf(stderr, "ни один сервер не ответил на broadcast %s:%d\n", bcast, DISCOVERY_PORT);
        return 1;
    }
    printf("серверов найдено: %d\n", count);

    t0 = now_sec();
    /* сначала раздаём задания всем, потом собираем: серверы считают одновременно */
    for (int i = 0; i < count; i++) {
        struct server *s = &servers[i];
        char line[256];
        int len;

        s->points = npoints / count + (i < npoints % count ? 1 : 0);
        s->sock = socket(AF_INET, SOCK_STREAM, 0);
        if (s->sock < 0)
            die("socket tcp");
        if (connect(s->sock, (struct sockaddr *)&s->addr, sizeof(s->addr)) < 0)
            die("connect");
        len = snprintf(line, sizeof(line), "TASK %.17g %.17g %.17g %lld %u\n",
                       X_FROM, X_TO, Y_MAX, s->points, seed + 104729u * i);
        if (send(s->sock, line, len, MSG_NOSIGNAL) != len)
            die("send");
        printf("  %s:%d <- %lld точек\n", inet_ntoa(s->addr.sin_addr),
               ntohs(s->addr.sin_port), s->points);
    }

    for (int i = 0; i < count; i++) {
        char line[256];
        long long hits;

        if (read_line(servers[i].sock, line, sizeof(line)) < 0 ||
            sscanf(line, "RESULT %lld", &hits) != 1) {
            fprintf(stderr, "сервер %s:%d не вернул результат\n",
                    inet_ntoa(servers[i].addr.sin_addr), ntohs(servers[i].addr.sin_port));
            return 1;
        }
        total_hits += hits;
        close(servers[i].sock);
    }
    t1 = now_sec();

    integral = (double)total_hits / npoints * (X_TO - X_FROM) * Y_MAX;
    exact = -cos(X_TO) + cos(X_FROM);
    printf("servers=%d points=%lld time=%.4f integral=%.6f exact=%.6f error=%.2e\n",
           count, npoints, t1 - t0, integral, exact, fabs(integral - exact));
    return 0;

usage:
    fprintf(stderr, "использование: client [-b broadcast_адрес] [-w ожидание_мс] <число_точек>\n");
    return 2;
}
