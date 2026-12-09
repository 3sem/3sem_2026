#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <pthread.h>
#include <stdint.h>
#include <errno.h>
#include "thpool.h"

#define MAX_CLIENTS 64
#define REG_REQ_FIFO "/tmp/srv_reg_req"
#define REG_ACK_FIFO "/tmp/srv_reg_ack"
#define BUF_SIZE 4096

typedef struct {
    int active;
    int tx_fd;
    int rx_fd;
    pthread_mutex_t rx_mutex;
} client_t;

typedef struct {
    client_t* client;
    char filename[256];
} job_arg_t;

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

void send_file_task(void* arg) {
    job_arg_t* job = (job_arg_t*)arg;
    client_t* cli = job->client;

    int file_fd = open(job->filename, O_RDONLY);
    int64_t file_size = -1;

    if (file_fd >= 0) {
        struct stat st;
        if (fstat(file_fd, &st) == 0 && S_ISREG(st.st_mode)) {
            file_size = st.st_size;
        } else {
            close(file_fd);
            file_fd = -1;
        }
    }

    pthread_mutex_lock(&cli->rx_mutex);

    if (write_all(cli->rx_fd, &file_size, sizeof(file_size)) < 0) {
        perror("write file_size");
    } else if (file_fd >= 0 && file_size > 0) {
        char buf[BUF_SIZE];
        ssize_t bytes_read;
        while ((bytes_read = read(file_fd, buf, sizeof(buf))) > 0) {
            if (write_all(cli->rx_fd, buf, (size_t)bytes_read) < 0) {
                perror("write file chunk");
                break;
            }
        }
    }

    pthread_mutex_unlock(&cli->rx_mutex);

    if (file_fd >= 0) {
        close(file_fd);
    }

    printf("[Worker] Файл '%s' (%ld байт) обработан для rx_fd=%d\n",
           job->filename, file_size, cli->rx_fd);
    free(job);
}

static void handle_register_line(const char* line, client_t* clients, int* fd_to_client,
                                 fd_set* master_fds, int* max_fd, int reg_ack_fd,
                                 pthread_mutex_t* reg_mutex) {
    char cmd[32], tx_path[200], rx_path[200];
    if (sscanf(line, "%31s %199s %199s", cmd, tx_path, rx_path) != 3 ||
        strcmp(cmd, "REGISTER") != 0) {
        return;
    }

    pthread_mutex_lock(reg_mutex);

    int slot = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) {
            slot = i;
            break;
        }
    }

    if (slot != -1) {
        int c_tx = open(tx_path, O_RDWR);
        int c_rx = open(rx_path, O_RDWR);
        if (c_tx >= 0 && c_rx >= 0 && c_tx < FD_SETSIZE) {
            clients[slot].active = 1;
            clients[slot].tx_fd = c_tx;
            clients[slot].rx_fd = c_rx;
            pthread_mutex_init(&clients[slot].rx_mutex, NULL);
            fd_to_client[c_tx] = slot;

            FD_SET(c_tx, master_fds);
            if (c_tx > *max_fd) *max_fd = c_tx;

            if (write_all(reg_ack_fd, "ACK\n", 4) < 0) {
                perror("write ACK");
            }
            printf("[Server] Клиент #%d зарегистрирован (tx=%s, rx=%s)\n",
                   slot, tx_path, rx_path);
        } else {
            if (c_tx >= 0) close(c_tx);
            if (c_rx >= 0) close(c_rx);
        }
    }

    pthread_mutex_unlock(reg_mutex);
}

int main(void) {
    mkfifo(REG_REQ_FIFO, 0666);
    mkfifo(REG_ACK_FIFO, 0666);

    int reg_req_fd = open(REG_REQ_FIFO, O_RDWR);
    int reg_ack_fd = open(REG_ACK_FIFO, O_RDWR);
    if (reg_req_fd < 0 || reg_ack_fd < 0) {
        perror("open reg fifos");
        exit(EXIT_FAILURE);
    }

    client_t clients[MAX_CLIENTS];
    memset(clients, 0, sizeof(clients));

    int fd_to_client[FD_SETSIZE];
    for (int i = 0; i < FD_SETSIZE; i++) fd_to_client[i] = -1;

    pthread_mutex_t reg_mutex = PTHREAD_MUTEX_INITIALIZER;
    threadpool pool = thpool_init(4, 128);

    fd_set master_fds, read_fds;
    FD_ZERO(&master_fds);
    FD_SET(reg_req_fd, &master_fds);
    int max_fd = reg_req_fd;

    char reg_acc[2048] = {0};
    size_t reg_acc_len = 0;

    printf("Сервер запущен. Ожидание клиентов...\n");

    while (1) {
        read_fds = master_fds;
        int ready = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        if (FD_ISSET(reg_req_fd, &read_fds)) {
            ready--;
            ssize_t n = read(reg_req_fd, reg_acc + reg_acc_len, sizeof(reg_acc) - 1 - reg_acc_len);
            if (n > 0) {
                reg_acc_len += (size_t)n;
                reg_acc[reg_acc_len] = '\0';

                char* line_start = reg_acc;
                char* newline;
                while ((newline = strchr(line_start, '\n')) != NULL) {
                    *newline = '\0';
                    handle_register_line(line_start, clients, fd_to_client,
                                         &master_fds, &max_fd, reg_ack_fd, &reg_mutex);
                    line_start = newline + 1;
                }

                size_t rem = strlen(line_start);
                memmove(reg_acc, line_start, rem);
                reg_acc_len = rem;
                reg_acc[reg_acc_len] = '\0';
            }
        }

        for (int fd = 0; fd <= max_fd && ready > 0; fd++) {
            if (fd != reg_req_fd && FD_ISSET(fd, &read_fds)) {
                ready--;
                int idx = fd_to_client[fd];
                if (idx == -1) continue;

                char buf[512] = {0};
                ssize_t n = read(fd, buf, sizeof(buf) - 1);
                if (n > 0) {
                    char* saveptr = NULL;
                    char* line = strtok_r(buf, "\n", &saveptr);
                    while (line != NULL) {
                        char cmd[32], filename[256];
                        if (sscanf(line, "%31s %255s", cmd, filename) == 2 &&
                            strcmp(cmd, "GET") == 0) {

                            job_arg_t* job = malloc(sizeof(job_arg_t));
                            job->client = &clients[idx];
                            strncpy(job->filename, filename, sizeof(job->filename) - 1);
                            job->filename[sizeof(job->filename) - 1] = '\0';

                            if (thpool_add_work(pool, send_file_task, job) != 0) {
                                free(job);
                            }
                        }
                        line = strtok_r(NULL, "\n", &saveptr);
                    }
                }
            }
        }
    }

    thpool_destroy(pool);
    return 0;
}

