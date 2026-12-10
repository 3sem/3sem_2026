#include "ipc_bench.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define FIFO_PATH "/tmp/ipc_bench_fifo"

union semun {
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};

struct msgbuf_custom {
    long mtype;
    size_t size;
    char mtext[];
};

struct shmbuf_custom {
    size_t size;
    char data[];
};

void run_fifo(const char *file_in, const char *file_out, size_t buf_size) {
    mkfifo(FIFO_PATH, 0666);

    pid_t pid = fork();
    if (pid == 0) {
        int fd_out = open(file_out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int fd_fifo = open(FIFO_PATH, O_RDONLY);
        char *buf = malloc(buf_size);
        ssize_t bytes;

        while ((bytes = read(fd_fifo, buf, buf_size)) > 0) {
            if (write(fd_out, buf, bytes) != bytes) {
                perror("FIFO child write error");
                exit(1);
            }
        }

        free(buf);
        close(fd_fifo);
        close(fd_out);
        exit(0);
    } else {
        int fd_in = open(file_in, O_RDONLY);
        int fd_fifo = open(FIFO_PATH, O_WRONLY);
        char *buf = malloc(buf_size);
        ssize_t bytes;

        while ((bytes = read(fd_in, buf, buf_size)) > 0) {
            if (write(fd_fifo, buf, bytes) != bytes) {
                perror("FIFO parent write error");
                exit(1);
            }
        }

        free(buf);
        close(fd_fifo);
        close(fd_in);
        wait(NULL);
        unlink(FIFO_PATH);
    }
}

void run_mq(const char *file_in, const char *file_out, size_t buf_size) {
    int msqid = msgget(IPC_PRIVATE, 0666 | IPC_CREAT);

    pid_t pid = fork();
    if (pid == 0) {
        int fd_out = open(file_out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        struct msgbuf_custom *msg = malloc(sizeof(*msg) + buf_size);

        while (1) {
            msgrcv(msqid, msg, sizeof(msg->size) + buf_size, 1, 0);
            if (msg->size == 0) {
                break;
            }

            if (write(fd_out, msg->mtext, msg->size) != (ssize_t)msg->size) {
                perror("MQ child write error");
                exit(1);
            }
        }

        free(msg);
        close(fd_out);
        exit(0);
    } else {
        int fd_in = open(file_in, O_RDONLY);
        struct msgbuf_custom *msg = malloc(sizeof(*msg) + buf_size);
        msg->mtype = 1;
        ssize_t bytes;

        while ((bytes = read(fd_in, msg->mtext, buf_size)) > 0) {
            msg->size = (size_t)bytes;
            msgsnd(msqid, msg, sizeof(msg->size) + msg->size, 0);
        }

        msg->size = 0;
        msgsnd(msqid, msg, sizeof(msg->size), 0);

        free(msg);
        close(fd_in);
        wait(NULL);
        msgctl(msqid, IPC_RMID, NULL);
    }
}

void run_shm(const char *file_in, const char *file_out, size_t buf_size) {
    int shmid = shmget(IPC_PRIVATE, sizeof(struct shmbuf_custom) + buf_size,
                       0666 | IPC_CREAT);
    int semid = semget(IPC_PRIVATE, 2, 0666 | IPC_CREAT);

    union semun su;
    su.val = 1;
    semctl(semid, 0, SETVAL, su);
    su.val = 0;
    semctl(semid, 1, SETVAL, su);

    pid_t pid = fork();
    if (pid == 0) {
        int fd_out = open(file_out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        struct shmbuf_custom *shm = shmat(shmid, NULL, 0);
        struct sembuf wait_full = {1, -1, 0};
        struct sembuf signal_empty = {0, 1, 0};

        while (1) {
            semop(semid, &wait_full, 1);
            if (shm->size == 0) {
                break;
            }

            if (write(fd_out, shm->data, shm->size) != (ssize_t)shm->size) {
                perror("SHM child write error");
                exit(1);
            }

            semop(semid, &signal_empty, 1);
        }

        shmdt(shm);
        close(fd_out);
        exit(0);
    } else {
        int fd_in = open(file_in, O_RDONLY);
        struct shmbuf_custom *shm = shmat(shmid, NULL, 0);
        struct sembuf wait_empty = {0, -1, 0};
        struct sembuf signal_full = {1, 1, 0};

        while (1) {
            /* Получатель должен закончить запись предыдущего блока в файл. */
            semop(semid, &wait_empty, 1);

            ssize_t bytes = read(fd_in, shm->data, buf_size);
            if (bytes <= 0) {
                break;
            }

            shm->size = (size_t)bytes;
            semop(semid, &signal_full, 1);
        }

        /* Буфер уже захвачен. Нулевая длина завершает приём. */
        shm->size = 0;
        semop(semid, &signal_full, 1);

        shmdt(shm);
        close(fd_in);
        wait(NULL);
        shmctl(shmid, IPC_RMID, NULL);
        semctl(semid, 0, IPC_RMID);
    }
}