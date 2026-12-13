#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

volatile sig_atomic_t got_ack = 0;

void sleep_ms(long ms);

void on_ack(int sig);

int pack_chunk(const unsigned char *buf, int len);

int send_with_retry(pid_t pid, int sig, union sigval sv);

ssize_t read_all(int fd, unsigned char *buf, size_t len);

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf (stderr, "pid_получателя файл_ввода\n");
        return 1;
    }

    pid_t recv_pid = (pid_t)strtol(argv[1], NULL, 10);
    if (recv_pid <= 0) {
        const char msg[] = "Некорректный PID\n";
        write(STDERR_FILENO, msg, sizeof(msg) - 1);
        return 1;
    }

    int in_fd = open(argv[2], O_RDONLY);
    if (in_fd < 0) {
        perror("open");
        return 1;
    }

    struct stat st;
    if (fstat(in_fd, &st) != 0) {
        perror("fstat");
        close(in_fd);
        return 1;
    }

    if (st.st_size < 0) {
        const char msg[] = "Некорректный размер файла\n";
        write(STDERR_FILENO, msg, sizeof(msg) - 1);
        close(in_fd);
        return 1;
    }

    size_t fsize = (size_t)st.st_size;
    unsigned char *buf = NULL;
    if (fsize > 0) {
        buf = malloc(fsize);
        if (!buf) {
            perror("malloc");
            close(in_fd);
            return 1;
        }
        ssize_t nread = read_all(in_fd, buf, fsize);
        if (nread < 0 || (size_t)nread != fsize) {
            perror("read");
            free(buf);
            close(in_fd);
            return 1;
        }
    }

    if (close(in_fd) != 0) {
        perror("close");
        free(buf);
        return 1;
    }

    struct sigaction sa_ack = {0};
    sa_ack.sa_handler = on_ack;
    sigemptyset(&sa_ack.sa_mask);
    sa_ack.sa_flags = 0;
    if (sigaction(SIGRTMIN + 2, &sa_ack, NULL) != 0) {
        perror("sigaction");
        free(buf);
        return 1;
    }

    sigset_t block_mask, wait_mask, old_mask;
    sigemptyset(&block_mask);
    sigaddset(&block_mask, SIGRTMIN + 2);
    sigemptyset(&wait_mask);

    if (sigprocmask(SIG_BLOCK, &block_mask, &old_mask) != 0) {
        perror("sigprocmask");
        free(buf);
        return 1;
    }

    size_t offset = 0;
    while (offset < fsize) {
        size_t rem = fsize - offset;
        int len = (rem >= 3) ? 3 : (int)rem;

        union sigval sv = {0};
        sv.sival_int = pack_chunk(buf + offset, len);

        got_ack = 0;
        if (send_with_retry(recv_pid, SIGRTMIN, sv) != 0) {
            sigprocmask(SIG_SETMASK, &old_mask, NULL);
            free(buf);
            return 1;
        }

        while (!got_ack) {
            sigsuspend(&wait_mask);
        }

        offset += (size_t)len;
    }

    union sigval end_sv = { .sival_int = 0 };
    send_with_retry(recv_pid, SIGRTMIN + 1, end_sv);

    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    free(buf);
    return 0;
}

void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
    }
}

void on_ack(int sig) {
    (void)sig;
    got_ack = 1;
}

int pack_chunk(const unsigned char *buf, int len) {
    unsigned int packed = ((unsigned int)len & 0xFF) << 24;

    if (len > 0) {
        packed |= (unsigned int)buf[0];
    }
    if (len > 1) {
        packed |= (unsigned int)buf[1] << 8;
    }
    if (len > 2) {
        packed |= (unsigned int)buf[2] << 16;
    }

    return (int)packed;
}

int send_with_retry(pid_t pid, int sig, union sigval sv) {
    while (1) {
        if (sigqueue(pid, sig, sv) == 0) {
            return 0;
        }
        if (errno == EAGAIN) {
            sleep_ms(1);
            continue;
        }
        perror("sigqueue");
        return -1;
    }
}

ssize_t read_all(int fd, unsigned char *buf, size_t len) {
    size_t total = 0;
    while (total < len) {
        ssize_t n = read(fd, buf + total, len - total);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            break;
        }
        total += (size_t)n;
    }
    return (ssize_t)total;
}