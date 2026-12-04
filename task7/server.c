#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <stdint.h>
#include <errno.h>
#include "thpool.h"

#define MAX_CLIENTS 64
#define REG_REQ_FIFO "/tmp/srv_reg_req"
#define REG_ACK_FIFO "/tmp/srv_reg_ack"
#define BUF_SIZE 4096

typedef struct {
    int active;
    int tx_fd; // Сервер читает команды отсюда
    int rx_fd; // Сервер пишет файлы сюда
} client_t;

typedef struct {
    int rx_fd;
    char filename[256];
} job_arg_t;

// Функция, выполняемая в потоке из пула
void send_file_task(void* arg) {
    job_arg_t* job = (job_arg_t*)arg;
    int file_fd = open(job->filename, O_RDONLY);
    int64_t file_size = -1;

    if (file_fd >= 0) {
        struct stat st;
        if (fstat(file_fd, &st) == 0) {
            file_size = st.st_size;
        }
    }

    // Отправляем размер файла (или -1 при ошибке)
    write(job->rx_fd, &file_size, sizeof(file_size));

    if (file_fd >= 0 && file_size > 0) {
        char buf[BUF_SIZE];
        ssize_t bytes_read;
        while ((bytes_read = read(file_fd, buf, sizeof(buf))) > 0) {
            ssize_t total_written = 0;
            while (total_written < bytes_read) {
                ssize_t w = write(job->rx_fd, buf + total_written, bytes_read - total_written);
                if (w <= 0) break;
                total_written += w;
            }
        }
        close(file_fd);
    }

    printf("[Worker] Файл '%s' (%ld байт) обработан для rx_fd=%d\n",
           job->filename, file_size, job->rx_fd);
    free(job);
}

int main() {
    mkfifo(REG_REQ_FIFO, 0666);
    mkfifo(REG_ACK_FIFO, 0666);

    // Открываем O_RDWR согласно условию задачи, чтобы не ловить EOF в select()
    int reg_req_fd = open(REG_REQ_FIFO, O_RDWR);
    int reg_ack_fd = open(REG_ACK_FIFO, O_RDWR);
    if (reg_req_fd < 0 || reg_ack_fd < 0) {
        perror("open reg fifos");
        exit(EXIT_FAILURE);
    }

    client_t clients[MAX_CLIENTS] = {0};
    // Таблица прямого отображения fd -> индекс клиента за O(1)
    int fd_to_client[FD_SETSIZE];
    for (int i = 0; i < FD_SETSIZE; i++) fd_to_client[i] = -1;

    threadpool pool = thpool_init(4, 128);

    fd_set master_fds, read_fds;
    FD_ZERO(&master_fds);
    FD_SET(reg_req_fd, &master_fds);
    int max_fd = reg_req_fd;

    printf("Сервер запущен. Ожидание клиентов...\n");

    while (1) {
        read_fds = master_fds;
        // 1 системный вызов на проверку всех дескрипторов
        int ready = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        // Проверяем канал регистрации
        if (FD_ISSET(reg_req_fd, &read_fds)) {
            ready--;
            char buf[512] = {0};
            ssize_t n = read(reg_req_fd, buf, sizeof(buf) - 1);
            if (n > 0) {
                char cmd[32], tx_path[200], rx_path[200];
                if (sscanf(buf, "%31s %199s %199s", cmd, tx_path, rx_path) == 3 &&
                    strcmp(cmd, "REGISTER") == 0) {
                    
                    int slot = -1;
                    for (int i = 0; i < MAX_CLIENTS; i++) {
                        if (!clients[i].active) { slot = i; break; }
                    }

                    if (slot != -1) {
                        int c_tx = open(tx_path, O_RDWR);
                        int c_rx = open(rx_path, O_RDWR);
                        if (c_tx >= 0 && c_rx >= 0 && c_tx < FD_SETSIZE) {
                            clients[slot].active = 1;
                            clients[slot].tx_fd = c_tx;
                            clients[slot].rx_fd = c_rx;
                            fd_to_client[c_tx] = slot;

                            FD_SET(c_tx, &master_fds);
                            if (c_tx > max_fd) max_fd = c_tx;

                            write(reg_ack_fd, "ACK\n", 4);
                            printf("[Server] Клиент #%d зарегистрирован (tx=%s, rx=%s)\n",
                                   slot, tx_path, rx_path);
                        }
                    }
                }
            }
        }

        // Проверяем клиентские TX-дескрипторы (прерываемся, как только ready == 0)
        for (int fd = 0; fd <= max_fd && ready > 0; fd++) {
            if (fd != reg_req_fd && FD_ISSET(fd, &read_fds)) {
                ready--;
                int idx = fd_to_client[fd];
                if (idx == -1) continue;

                char buf[512] = {0};
                ssize_t n = read(fd, buf, sizeof(buf) - 1);
                if (n > 0) {
                    char cmd[32], filename[256];
                    if (sscanf(buf, "%31s %255s", cmd, filename) == 2 &&
                        strcmp(cmd, "GET") == 0) {
                        
                        job_arg_t* job = malloc(sizeof(job_arg_t));
                        job->rx_fd = clients[idx].rx_fd;
                        strncpy(job->filename, filename, sizeof(job->filename) - 1);
                        job->filename[sizeof(job->filename) - 1] = '\0';

                        thpool_add_work(pool, send_file_task, job);
                    }
                }
            }
        }
    }

    thpool_destroy(pool);
    return 0;
}

