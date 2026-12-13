#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

volatile sig_atomic_t has_msg = 0;
volatile sig_atomic_t msg_val = 0;
volatile sig_atomic_t sender_pid = 0;
volatile sig_atomic_t done = 0;

void sleep_ms(long ms);

void on_data(int sig, siginfo_t *info, void *ctx);

void on_done(int sig, siginfo_t *info, void *ctx);

void send_ack(pid_t pid);

int write_all(int fd, const unsigned char *buf, size_t len);

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf (stderr, "файл вывода\n");
        return 1;
    }

    int out_fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        perror("open");
        return 1;
    }

    struct sigaction sa = {0};
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);

    sa.sa_sigaction = on_data;
    if (sigaction(SIGRTMIN, &sa, NULL) != 0) {
        perror("sigaction SIGRTMIN");
        close(out_fd);
        return 1;
    }

    sa.sa_sigaction = on_done;
    if (sigaction(SIGRTMIN + 1, &sa, NULL) != 0) {
        perror("sigaction SIGRTMIN+1");
        close(out_fd);
        return 1;
    }

    sigset_t block_mask, wait_mask, old_mask;
    sigemptyset(&block_mask);
    sigaddset(&block_mask, SIGRTMIN);
    sigaddset(&block_mask, SIGRTMIN + 1);
    sigemptyset(&wait_mask);

    if (sigprocmask(SIG_BLOCK, &block_mask, &old_mask) != 0) {
        perror("sigprocmask");
        close(out_fd);
        return 1;
    }

    printf("PID получателя: %d\n", (int)getpid());
    fflush(stdout);

    while (!done) {
        while (!has_msg && !done) {
            sigsuspend(&wait_mask);
        }

        if (has_msg) {
            int v = msg_val;
            pid_t pid = (pid_t)sender_pid;
            has_msg = 0;

            int len = (v >> 24) & 0xFF;
            if (len < 0) len = 0;
            if (len > 3) len = 3;

            unsigned char chunk[3];
            for (int i = 0; i < len; i++) {
                chunk[i] = (unsigned char)((v >> (i * 8)) & 0xFF);
            }

            if (len > 0 && write_all(out_fd, chunk, (size_t)len) != 0) {
                perror("write");
                send_ack(pid);
                sigprocmask(SIG_SETMASK, &old_mask, NULL);
                close(out_fd);
                return 1;
            }

            send_ack(pid);
        }
    }

    printf("Файл записан в '%s', передача завершена.\n", argv[1]);
    fflush(stdout);

    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    if (close(out_fd) != 0) {
        perror("close");
        return 1;
    }
    return 0;
}

void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
    }
}

void on_data(int sig, siginfo_t *info, void *ctx) {
    (void)sig;
    (void)ctx;
    if (info) {
        msg_val = info->si_value.sival_int;
        if (info->si_pid > 0) {
            sender_pid = info->si_pid;
        }
        has_msg = 1;
    }
}

void on_done(int sig, siginfo_t *info, void *ctx) {
    (void)sig;
    (void)ctx;
    if (info && info->si_pid > 0) {
        sender_pid = info->si_pid;
    }
    done = 1;
}

void send_ack(pid_t pid) {
    if (pid <= 0) return;
    union sigval ack = { .sival_int = 1 };
    while (sigqueue(pid, SIGRTMIN + 2, ack) != 0) {
        if (errno == EAGAIN) {
            sleep_ms(1);
            continue;
        }
        perror("sigqueue ACK");
        break;
    }
}

int write_all(int fd, const unsigned char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}