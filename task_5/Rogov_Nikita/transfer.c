/*
 * Задание 5.
 * Сборка: gcc -std=c11 -Wall -Wextra transfer.c -o transfer
 *
 * Терминал 1: ./transfer recv copy.bin
 * Запустите отправителя в течение 10 секунд после запуска приёмника.
 * Терминал 2:
 *   printf 'Проверка\n' > original.bin
 *   ./transfer send 12345 original.bin
 *   cmp original.bin copy.bin
 *
 * Вместо 12345 укажите PID, который напечатал приёмник.
 * Если cmp ничего не вывел, файлы совпали.
 * При повторной проверке укажите новое имя копии.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { END = -1, ACK = -2 };

static int transfer_signal;
static sigset_t signals;

static int send_value(pid_t pid, int value)
{
    union sigval message = {.sival_int = value};
    return sigqueue(pid, transfer_signal, message);
}

static int wait_value(pid_t pid, siginfo_t *message)
{
    struct timespec deadline;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) < 0)
        return -1;
    deadline.tv_sec += 10;

    /* Пересчитываем остаток, чтобы посторонний сигнал не продлевал ожидание. */
    for (;;) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
            return -1;
        struct timespec timeout = {
            .tv_sec = deadline.tv_sec - now.tv_sec,
            .tv_nsec = deadline.tv_nsec - now.tv_nsec
        };
        if (timeout.tv_nsec < 0) {
            --timeout.tv_sec;
            timeout.tv_nsec += 1000000000L;
        }
        if (timeout.tv_sec < 0 || (timeout.tv_sec == 0 && timeout.tv_nsec == 0)) {
            errno = ETIMEDOUT;
            return -1;
        }

        if (sigtimedwait(&signals, message, &timeout) < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN)
                errno = ETIMEDOUT;
            return -1;
        }
        if (message->si_code == SI_QUEUE && (pid == 0 || message->si_pid == pid))
            return 0;
    }
}

static int send_file(pid_t pid, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        perror(path);
        return 1;
    }

    int failed = 0;
    for (;;) {
        int byte = fgetc(file);
        if (ferror(file)) {
            perror(path);
            failed = 1;
            break;
        }

        /* Перед следующим байтом ждём подтверждения предыдущего. */
        siginfo_t reply;
        if (send_value(pid, byte == EOF ? END : byte) < 0 ||
            wait_value(pid, &reply) < 0) {
            perror("send");
            failed = 1;
            break;
        }
        if (reply.si_value.sival_int != ACK) {
            fputs("Unexpected reply\n", stderr);
            failed = 1;
            break;
        }
        if (byte == EOF)
            break;
    }
    fclose(file);
    return failed;
}

static int receive_file(const char *path)
{
    FILE *file = fopen(path, "wbx");
    if (file == NULL) {
        perror(path);
        return 1;
    }

    printf("%ld\n", (long)getpid());
    fflush(stdout);

    pid_t sender = 0;
    for (;;) {
        siginfo_t message;
        if (wait_value(sender, &message) < 0) {
            perror("receive");
            break;
        }
        sender = message.si_pid;
        int value = message.si_value.sival_int;
        if (value == END) {
            if (fclose(file) == EOF) {
                perror(path);
                unlink(path);
                return 1;
            }
            if (send_value(sender, ACK) == 0)
                return 0;
            perror("final ACK");
            return 1;
        }
        if (value < 0 || value > 255) {
            fputs("Unexpected value\n", stderr);
            break;
        }
        if (fputc(value, file) == EOF || send_value(sender, ACK) < 0) {
            perror("write or ACK");
            break;
        }
    }

    fclose(file);
    unlink(path);
    return 1;
}

int main(int argc, char **argv)
{
    transfer_signal = SIGRTMIN;
    /* Сигнал забираем синхронно, чтобы не пропустить его между вызовами. */
    sigemptyset(&signals);
    sigaddset(&signals, transfer_signal);
    if (sigprocmask(SIG_BLOCK, &signals, NULL) < 0) {
        perror("sigprocmask");
        return 1;
    }

    if (argc == 3 && strcmp(argv[1], "recv") == 0)
        return receive_file(argv[2]);

    if (argc == 4 && strcmp(argv[1], "send") == 0) {
        char *end;
        errno = 0;
        long pid = strtol(argv[2], &end, 10);
        if (!errno && *end == '\0' && pid > 1 && pid <= INT_MAX && pid != getpid())
            return send_file((pid_t)pid, argv[3]);
    }

    fprintf(stderr, "Usage: %s recv OUTPUT | %s send PID INPUT\n", argv[0], argv[0]);
    return 1;
}
