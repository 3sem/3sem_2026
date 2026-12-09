#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/msg.h>
#include <sys/wait.h>

/*
 * Задание 3, программа 2. Передача файла через очередь сообщений System V.
 *
 *   ./mq INPUT OUTPUT BUFFER
 *
 * Одно сообщение несёт не больше msgmax байт (8192),
 * поэтому блок больше этого размера режется на несколько сообщений.
 * Сообщение нулевой длины означает конец передачи.
 */

struct message {
    long type;
    char data[];
};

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

static size_t message_max(void)
{
    size_t value = 8192;
    FILE *file = fopen("/proc/sys/kernel/msgmax", "r");

    if (file != NULL) {
        if (fscanf(file, "%zu", &value) != 1)
            value = 8192;
        fclose(file);
    }
    return value;
}

static int transfer(int input, int output, size_t buffer_size)
{
    int id = msgget(IPC_PRIVATE, IPC_CREAT | 0600);
    if (id == -1) {
        perror("msgget");
        return 1;
    }

    size_t payload = message_max();
    if (payload > buffer_size)
        payload = buffer_size;

    struct message *message = malloc(sizeof(*message) + payload);
    char *buffer = malloc(buffer_size);
    if (message == NULL || buffer == NULL) {
        perror("malloc");
        return 1;
    }
    message->type = 1;

    double started = now_seconds();
    pid_t child = fork();
    if (child == -1) {
        perror("fork");
        return 1;
    }

    if (child == 0) {
        close(input);
        int result = 0;
        for (;;) {
            ssize_t received;
            do {
                received = msgrcv(id, message, payload, 1, 0);
            } while (received == -1 && errno == EINTR);
            if (received == -1) {
                perror("msgrcv");
                result = 1;
                break;
            }
            if (received == 0)
                break;
            if (write_all(output, message->data, (size_t)received) == -1) {
                result = 1;
                break;
            }
        }
        close(output);
        _exit(result);
    }

    close(output);
    int result = 0;
    ssize_t received;
    while ((received = read_some(input, buffer, buffer_size)) > 0) {
        size_t offset = 0;
        while (offset < (size_t)received) {
            size_t part = (size_t)received - offset;
            if (part > payload)
                part = payload;
            memcpy(message->data, buffer + offset, part);
            while (msgsnd(id, message, part, 0) == -1 && errno == EINTR)
                ;
            offset += part;
        }
    }
    if (received == -1)
        result = 1;
    if (result == 0)
        while (msgsnd(id, message, 0, 0) == -1 && errno == EINTR)
            ;

    if (wait_child(child) != 0)
        result = 1;

    msgctl(id, IPC_RMID, NULL);
    free(message);
    free(buffer);

    if (result == 0)
        printf("mechanism=mq\nbuffer=%zu\npayload=%zu\nseconds=%.6f\n",
               buffer_size, payload, now_seconds() - started);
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
