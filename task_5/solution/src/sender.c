/* Отправитель: читает файл и шлёт его получателю realtime-сигналами по 4 байта. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

static double now_sec(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void wait_ack(pid_t receiver, const sigset_t *set)
{
    siginfo_t info;

    for (;;) {
        if (wait_signal(set, &info, TIMEOUT_SEC) < 0) {
            if (errno == EAGAIN) {
                fprintf(stderr, "sender: получатель не отвечает %d с\n", TIMEOUT_SEC);
                exit(1);
            }
            die("sigtimedwait");
        }
        if (info.si_pid == receiver)
            return;
    }
}

int main(int argc, char **argv)
{
    pid_t receiver;
    int fd;
    sigset_t acks;
    unsigned char *buf;
    long long total = 0;
    int inflight = 0;
    int pad = 0;
    double t0, t1;

    if (argc != 3) {
        fprintf(stderr, "использование: sender <pid_получателя> <файл>\n");
        return 2;
    }
    receiver = (pid_t)atoi(argv[1]);
    if (receiver <= 0) {
        fprintf(stderr, "sender: плохой pid %s\n", argv[1]);
        return 2;
    }

    fd = open(argv[2], O_RDONLY);
    if (fd < 0)
        die(argv[2]);

    /* ACK ждём синхронно через sigtimedwait, поэтому сигнал блокируем */
    sigemptyset(&acks);
    sigaddset(&acks, SIG_ACK);
    if (sigprocmask(SIG_BLOCK, &acks, NULL) < 0)
        die("sigprocmask");

    buf = malloc(CHUNK + 4);
    if (buf == NULL)
        die("malloc");

    t0 = now_sec();
    for (;;) {
        size_t n = read_full(fd, buf, CHUNK);
        if (n == 0)
            break;
        total += n;

        /* хвост короче 4 байт добиваем нулями, получатель их отрежет */
        if (n % 4 != 0) {
            pad = 4 - n % 4;
            memset(buf + n, 0, pad);
            n += pad;
        }

        for (size_t i = 0; i < n; i += 4) {
            int word;

            memcpy(&word, buf + i, 4);
            send_signal(receiver, SIG_DATA, word);
            if (++inflight == WINDOW) {
                wait_ack(receiver, &acks);
                inflight = 0;
            }
        }
    }

    send_signal(receiver, SIG_END, pad);
    wait_ack(receiver, &acks);
    t1 = now_sec();

    printf("sender: %lld байт за %.3f с (%.2f МБ/с)\n",
           total, t1 - t0, total / (t1 - t0) / (1024 * 1024));

    free(buf);
    close(fd);
    return 0;
}
