#include <errno.h>
#include <fcntl.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/shm.h>
#include <sys/wait.h>

/*
 * Задание 3, программа 1. Передача файла через разделяемую память System V.
 *
 *   ./shm INPUT OUTPUT BUFFER
 *
 * Родитель читает файл блоками по BUFFER байт и кладёт их в разделяемую
 * память; потомок забирает блоки и пишет в OUTPUT. Доступ к блоку
 * синхронизируется двумя семафорами: empty и full.
 */

static double now_seconds(void)
{
    struct timespec moment;
    clock_gettime(CLOCK_MONOTONIC, &moment);
    return (double)moment.tv_sec + (double)moment.tv_nsec / 1e9;
}

static int write_all(int fd, const void *data, size_t size)
{
    const char *bytes = data;
    size_t done = 0;

    while (done < size) {
        ssize_t written = write(fd, bytes + done, size - done);
        if (written == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        done += (size_t)written;
    }
    return 0;
}

static ssize_t read_some(int fd, void *data, size_t size)
{
    ssize_t result;
    do {
        result = read(fd, data, size);
    } while (result == -1 && errno == EINTR);
    return result;
}

static int wait_child(pid_t child)
{
    int status;
    while (waitpid(child, &status, 0) == -1 && errno == EINTR)
        ;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

struct shared_buffer {
    sem_t empty;
    sem_t full;
    size_t length;
    char data[];
};

static int receive_shared(struct shared_buffer *shared, int output)
{
    for (;;) {
        while (sem_wait(&shared->full) == -1 && errno == EINTR)
            ;
        if (shared->length == 0)
            return 0;
        if (write_all(output, shared->data, shared->length) == -1)
            return 1;
        sem_post(&shared->empty);
    }
}

static int transfer(int input, int output, size_t buffer_size)
{
    int id = shmget(IPC_PRIVATE, sizeof(struct shared_buffer) + buffer_size,
                    IPC_CREAT | 0600);
    if (id == -1) {
        perror("shmget");
        return 1;
    }

    struct shared_buffer *shared = shmat(id, NULL, 0);
    shmctl(id, IPC_RMID, NULL);
    if (shared == (void *)-1) {
        perror("shmat");
        return 1;
    }

    sem_init(&shared->empty, 1, 1);
    sem_init(&shared->full, 1, 0);
    shared->length = 0;

    double started = now_seconds();
    pid_t child = fork();
    if (child == -1) {
        perror("fork");
        return 1;
    }

    if (child == 0) {
        close(input);
        int status = receive_shared(shared, output);
        close(output);
        shmdt(shared);
        _exit(status);
    }

    close(output);
    int result = 0;
    for (;;) {
        while (sem_wait(&shared->empty) == -1 && errno == EINTR)
            ;
        ssize_t received = read_some(input, shared->data, buffer_size);
        if (received == -1) {
            perror("read");
            result = 1;
            break;
        }
        shared->length = (size_t)received;
        sem_post(&shared->full);
        if (received == 0)
            break;
    }

    if (wait_child(child) != 0)
        result = 1;

    sem_destroy(&shared->empty);
    sem_destroy(&shared->full);
    shmdt(shared);

    if (result == 0)
        printf("mechanism=shm\nbuffer=%zu\nseconds=%.6f\n",
               buffer_size, now_seconds() - started);
    return result;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "Usage: %s INPUT OUTPUT BUFFER\n", argv[0]);
        return 1;
    }

    size_t buffer_size = (size_t)strtoull(argv[3], NULL, 10);
    if (buffer_size == 0) {
        fprintf(stderr, "bad buffer size\n");
        return 1;
    }

    int input = open(argv[1], O_RDONLY);
    int output = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (input == -1 || output == -1) {
        perror("open");
        return 1;
    }

    int result = transfer(input, output, buffer_size);
    close(input);
    return result;
}
