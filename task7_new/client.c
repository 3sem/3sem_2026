#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <semaphore.h>
#include <stdint.h>
#include <errno.h>

#define REG_REQ_FIFO "/tmp/srv_reg_req"
#define REG_ACK_FIFO "/tmp/srv_reg_ack"
#define REG_SEM_NAME "/srv_reg_sem"
#define BUF_SIZE 4096

static ssize_t write_all(int fd, const void* buf, size_t count) {
    size_t total = 0;
    const char* ptr = (const char*)buf;
    while (total < count) {
        ssize_t w = write(fd, ptr + total, count - total);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (w == 0) break;
        total += (size_t)w;
    }
    return (ssize_t)total;
}

static ssize_t read_all(int fd, void* buf, size_t count) {
    size_t total = 0;
    char* ptr = (char*)buf;
    while (total < count) {
        ssize_t r = read(fd, ptr + total, count - total);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) break;
        total += (size_t)r;
    }
    return (ssize_t)total;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Использование: %s <имя_файла_на_сервере>\n", argv[0]);
        return 1;
    }

    char tx_path[128], rx_path[128];
    pid_t pid = getpid();
    snprintf(tx_path, sizeof(tx_path), "/tmp/client_%d_tx", pid);
    snprintf(rx_path, sizeof(rx_path), "/tmp/client_%d_rx", pid);

    mkfifo(tx_path, 0666);
    mkfifo(rx_path, 0666);

    sem_t* sem = sem_open(REG_SEM_NAME, O_CREAT, 0666, 1);
    int reg_req_fd = open(REG_REQ_FIFO, O_WRONLY);
    int reg_ack_fd = open(REG_ACK_FIFO, O_RDONLY);

    sem_wait(sem);
    char reg_msg[512];
    snprintf(reg_msg, sizeof(reg_msg), "REGISTER %s %s\n", tx_path, rx_path);
    if (write_all(reg_req_fd, reg_msg, strlen(reg_msg)) < 0) {
        perror("write reg");
        sem_post(sem);
        return 1;
    }

    char ack[4] = {0};
    if (read_all(reg_ack_fd, ack, 4) != 4 || strncmp(ack, "ACK\n", 4) != 0) {
        fprintf(stderr, "Ошибка регистрации на сервере\n");
        sem_post(sem);
        return 1;
    }
    sem_post(sem);

    printf("[Client %d] Успешная регистрация!\n", pid);

    int tx_fd = open(tx_path, O_WRONLY);
    int rx_fd = open(rx_path, O_RDONLY);

    char get_msg[512];
    snprintf(get_msg, sizeof(get_msg), "GET %s\n", argv[1]);
    if (write_all(tx_fd, get_msg, strlen(get_msg)) < 0) {
        perror("write get");
        return 1;
    }

    int64_t file_size = 0;
    if (read_all(rx_fd, &file_size, sizeof(file_size)) != sizeof(file_size)) {
        fprintf(stderr, "Ошибка чтения размера файла\n");
        return 1;
    }

    if (file_size < 0) {
        printf("[Client %d] Файл '%s' не найден на сервере.\n", pid, argv[1]);
    } else {
        char out_name[300];
        snprintf(out_name, sizeof(out_name), "downloaded_%d_%s", pid, argv[1]);
        int out_fd = open(out_name, O_WRONLY | O_CREAT | O_TRUNC, 0666);

        int64_t received = 0;
        char buf[BUF_SIZE];
        while (received < file_size) {
            size_t to_read = (file_size - received > BUF_SIZE) ? BUF_SIZE : (file_size - received);
            ssize_t r = read(rx_fd, buf, to_read);
            if (r <= 0) break;
            if (write_all(out_fd, buf, (size_t)r) < 0) break;
            received += r;
        }
        close(out_fd);
        printf("[Client %d] Скачано %ld/%ld байт в '%s'\n", pid, received, file_size, out_name);
    }

    close(tx_fd);
    close(rx_fd);
    unlink(tx_path);
    unlink(rx_path);
    sem_close(sem);
    return 0;
}
