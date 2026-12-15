/* Сервер: отвечает на UDP-broadcast клиента и считает свою часть интеграла по TCP. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"

struct part {
    double a, b, ymax;
    long long points;
    unsigned int seed;
    long long hits;
};

static volatile sig_atomic_t stop_flag;

static void on_stop(int sig)
{
    (void)sig;
    stop_flag = 1;
}

static void die(const char *what)
{
    perror(what);
    exit(1);
}

static void *worker(void *arg)
{
    struct part *p = arg;
    unsigned int seed = p->seed;
    long long hits = 0;

    for (long long i = 0; i < p->points; i++) {
        double x = p->a + (p->b - p->a) * rand_r(&seed) / RAND_MAX;
        double y = p->ymax * rand_r(&seed) / RAND_MAX;
        if (y <= f(x))
            hits++;
    }
    p->hits = hits;
    return NULL;
}

/* Своё задание сервер тоже делит между потоками, чтобы занять все ядра машины. */
static long long compute(double a, double b, double ymax, long long points,
                         unsigned int seed, int nthreads)
{
    pthread_t tids[nthreads];
    struct part parts[nthreads];
    long long hits = 0;

    for (int i = 0; i < nthreads; i++) {
        parts[i] = (struct part){
            .a = a, .b = b, .ymax = ymax,
            .points = points / nthreads + (i < points % nthreads ? 1 : 0),
            .seed = seed + 7919u * i,
        };
        pthread_create(&tids[i], NULL, worker, &parts[i]);
    }
    for (int i = 0; i < nthreads; i++) {
        pthread_join(tids[i], NULL);
        hits += parts[i].hits;
    }
    return hits;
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

static void handle_task(int conn, const struct sockaddr_in *from, int nthreads)
{
    char line[256];
    double a, b, ymax;
    long long points, hits;
    unsigned int seed;
    int len;

    if (read_line(conn, line, sizeof(line)) < 0 ||
        sscanf(line, "TASK %lf %lf %lf %lld %u", &a, &b, &ymax, &points, &seed) != 5 ||
        points <= 0) {
        fprintf(stderr, "плохое задание от %s\n", inet_ntoa(from->sin_addr));
        return;
    }
    printf("задание от %s: %lld точек на [%g, %g], потоков %d\n",
           inet_ntoa(from->sin_addr), points, a, b, nthreads);
    fflush(stdout);

    hits = compute(a, b, ymax, points, seed, nthreads);

    len = snprintf(line, sizeof(line), "RESULT %lld\n", hits);
    if (send(conn, line, len, MSG_NOSIGNAL) != len)
        perror("send");
}

int main(int argc, char **argv)
{
    int nthreads = (int)sysconf(_SC_NPROCESSORS_ONLN);
    int tcp_port = 0;   /* 0 - любой свободный, клиент узнает его из ответа на broadcast */
    int udp, tcp, opt, one = 1;
    struct sockaddr_in addr;
    socklen_t alen;
    struct sigaction sa;

    while ((opt = getopt(argc, argv, "t:p:")) != -1) {
        switch (opt) {
        case 't': nthreads = atoi(optarg); break;
        case 'p': tcp_port = atoi(optarg); break;
        default:
            fprintf(stderr, "использование: server [-t потоков] [-p tcp_порт]\n");
            return 2;
        }
    }
    if (nthreads < 1 || nthreads > 1024)
        nthreads = 1;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_stop;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* UDP: ждём broadcast. SO_REUSEADDR - чтобы несколько серверов на одной машине
       могли слушать один порт, широковещательный пакет получит каждый */
    udp = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp < 0)
        die("socket udp");
    setsockopt(udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(DISCOVERY_PORT);
    if (bind(udp, (struct sockaddr *)&addr, sizeof(addr)) < 0)
        die("bind udp");

    tcp = socket(AF_INET, SOCK_STREAM, 0);
    if (tcp < 0)
        die("socket tcp");
    setsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    addr.sin_port = htons(tcp_port);
    if (bind(tcp, (struct sockaddr *)&addr, sizeof(addr)) < 0)
        die("bind tcp");
    if (listen(tcp, 8) < 0)
        die("listen");
    alen = sizeof(addr);
    getsockname(tcp, (struct sockaddr *)&addr, &alen);
    tcp_port = ntohs(addr.sin_port);

    printf("сервер: UDP %d, TCP %d, потоков %d\n", DISCOVERY_PORT, tcp_port, nthreads);
    fflush(stdout);

    while (!stop_flag) {
        struct pollfd fds[2] = { { udp, POLLIN, 0 }, { tcp, POLLIN, 0 } };
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);

        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            die("poll");
        }

        if (fds[0].revents & POLLIN) {
            char msg[64];
            ssize_t r = recvfrom(udp, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&from, &flen);
            if (r > 0) {
                msg[r] = '\0';
                if (strncmp(msg, MSG_DISCOVER, strlen(MSG_DISCOVER)) == 0) {
                    char reply[64];
                    int len = snprintf(reply, sizeof(reply), "%s %d", MSG_HERE, tcp_port);
                    sendto(udp, reply, len, 0, (struct sockaddr *)&from, flen);
                }
            }
        }

        if (fds[1].revents & POLLIN) {
            flen = sizeof(from);
            int conn = accept(tcp, (struct sockaddr *)&from, &flen);
            if (conn >= 0) {
                handle_task(conn, &from, nthreads);
                close(conn);
            }
        }
    }

    close(udp);
    close(tcp);
    return 0;
}
