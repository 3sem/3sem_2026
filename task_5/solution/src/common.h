#ifndef COMMON_H
#define COMMON_H

#include <signal.h>
#include <stddef.h>
#include <sys/types.h>

/* SIGRTMIN в glibc вычисляется в рантайме, поэтому это макросы, а не константы */
#define SIG_DATA (SIGRTMIN)      /* 4 байта файла в sival_int */
#define SIG_END  (SIGRTMIN + 1)  /* конец файла, в sival_int число байт-заполнителей */
#define SIG_ACK  (SIGRTMIN + 2)  /* подтверждение от получателя */

/*
 * Отправитель шлёт WINDOW сигналов подряд и ждёт одно подтверждение.
 * Без подтверждений очередь получателя упирается в RLIMIT_SIGPENDING
 * и sigqueue начинает возвращать EAGAIN.
 */
#ifndef WINDOW
#define WINDOW 1024
#endif

#define CHUNK (64 * 1024)
#define TIMEOUT_SEC 5

void die(const char *what);
int wait_signal(const sigset_t *set, siginfo_t *info, int timeout_sec);
void send_signal(pid_t pid, int sig, int value);
size_t read_full(int fd, void *buf, size_t n);
void write_full(int fd, const void *buf, size_t n);

#endif
