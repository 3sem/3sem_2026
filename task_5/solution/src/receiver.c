/* Получатель: принимает файл, пришедший сигналами, и пишет его на диск. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"

int main(int argc, char **argv)
{
    sigset_t set;
    siginfo_t info;
    int fd;
    unsigned char *buf;
    size_t used = 0;
    long long words = 0;
    long long total = 0;
    pid_t sender = 0;

    if (argc != 2) {
        fprintf(stderr, "использование: receiver <выходной_файл>\n");
        return 2;
    }

    /*
     * Блокируем сигналы до того, как сообщить свой pid: иначе первый
     * SIGRTMIN может прийти раньше и по умолчанию убьёт процесс.
     */
    sigemptyset(&set);
    sigaddset(&set, SIG_DATA);
    sigaddset(&set, SIG_END);
    if (sigprocmask(SIG_BLOCK, &set, NULL) < 0)
        die("sigprocmask");

    fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        die(argv[1]);

    buf = malloc(CHUNK);
    if (buf == NULL)
        die("malloc");

    printf("receiver: pid %d, жду файл\n", getpid());
    fflush(stdout);

    for (;;) {
        /* первый сигнал ждём сколько угодно, дальше - с таймаутом */
        int sig = wait_signal(&set, &info, sender ? TIMEOUT_SEC : 0);
        if (sig < 0) {
            if (errno == EAGAIN) {
                fprintf(stderr, "receiver: отправитель пропал\n");
                return 1;
            }
            die("sigwaitinfo");
        }

        /* только sigqueue, обычный kill из терминала не считаем данными */
        if (info.si_code != SI_QUEUE)
            continue;
        if (sender == 0)
            sender = info.si_pid;
        else if (info.si_pid != sender)
            continue;

        if (sig == SIG_DATA) {
            /* сбрасываем буфер перед записью, а не после: последнее слово
               должно остаться в буфере, чтобы отрезать заполнитель */
            if (used == CHUNK) {
                write_full(fd, buf, used);
                total += used;
                used = 0;
            }
            memcpy(buf + used, &info.si_value.sival_int, 4);
            used += 4;
            if (++words % WINDOW == 0)
                send_signal(sender, SIG_ACK, 0);
        } else {
            int pad = info.si_value.sival_int;

            if (pad < 0 || pad > 3 || (size_t)pad > used) {
                fprintf(stderr, "receiver: битый сигнал конца файла\n");
                return 1;
            }
            write_full(fd, buf, used - pad);
            total += used - pad;
            break;
        }
    }

    if (close(fd) < 0)
        die("close");
    /* последнее подтверждение - уже после того, как файл записан */
    send_signal(sender, SIG_ACK, 0);

    printf("receiver: принято %lld байт от pid %d\n", total, sender);
    free(buf);
    return 0;
}
