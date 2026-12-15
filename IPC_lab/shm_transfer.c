#include "func_common.h"

#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/wait.h>

#define EMPTY 0
#define FULL  1
#define DONE  2

struct Shared {
    size_t size;
    char data[];
};

void sem_change(int id, int num, int value)
{
    struct sembuf op = {num, value, 0};

    while (semop(id, &op, 1) == -1) {
        if (errno != EINTR) {
            perror("semop");
            exit(1);
        }
    }
}

int main(int argc, char **argv)
{
    check_args(argc, argv);
    size_t buf_size = parse_buffer_size(argv[3]);

    if (buf_size > SIZE_MAX - sizeof(struct Shared)) {
        fprintf(stderr, "Buffer size is too large\n");
        return 1;
    }

    size_t file_size;
    char *input = read_file(argv[1], &file_size);
    char *output = malloc(file_size ? file_size : 1);
    if (!output) {
        perror("malloc");
        return 1;
    }

    int shmid = shmget(IPC_PRIVATE, sizeof(struct Shared) + buf_size,
                       IPC_CREAT | 0600);
    if (shmid == -1) {
        perror("shmget");
        return 1;
    }

    struct Shared *shm = shmat(shmid, NULL, 0);
    if (shm == (void *)-1) {
        perror("shmat");
        return 1;
    }

    int semid = semget(IPC_PRIVATE, 3, IPC_CREAT | 0600);
    if (semid == -1) {
        perror("semget");
        return 1;
    }

    if (semctl(semid, EMPTY, SETVAL, 1) == -1 ||
        semctl(semid, FULL, SETVAL, 0) == -1 ||
        semctl(semid, DONE, SETVAL, 0) == -1) {
        perror("semctl");
        return 1;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return 1;
    }

    if (pid == 0) {
        size_t offset = 0;

        for (;;) {
            sem_change(semid, FULL, -1);

            if (shm->size == 0) {
                sem_change(semid, DONE, 1);
                break;
            }

            memcpy(output + offset, shm->data, shm->size);
            offset += shm->size;
            sem_change(semid, EMPTY, 1);
        }

        save_file(argv[2], output, offset);
        shmdt(shm);
        free(input);
        free(output);
        _exit(0);
    }

    struct timespec start, finish;
    clock_gettime(CLOCK_MONOTONIC, &start);

    size_t offset = 0;
    while (offset < file_size) {
        size_t chunk = file_size - offset;
        if (chunk > buf_size)
            chunk = buf_size;

        sem_change(semid, EMPTY, -1);
        memcpy(shm->data, input + offset, chunk);
        shm->size = chunk;
        offset += chunk;
        sem_change(semid, FULL, 1);
    }

    sem_change(semid, EMPTY, -1);
    shm->size = 0;
    sem_change(semid, FULL, 1);
    sem_change(semid, DONE, -1);

    clock_gettime(CLOCK_MONOTONIC, &finish);
    printf("SHM transfer time: %.6f seconds\n",
           elapsed_seconds(start, finish));

    int status;
    waitpid(pid, &status, 0);

    shmdt(shm);
    shmctl(shmid, IPC_RMID, NULL);
    semctl(semid, 0, IPC_RMID);
    free(input);
    free(output);

    return (!WIFEXITED(status) || WEXITSTATUS(status) != 0);
}
