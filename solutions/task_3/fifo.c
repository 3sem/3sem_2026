#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>

/*
 * Задание 3, программа 3. Передача файла через именованный канал (FIFO).
 *
 *   ./fifo INPUT OUTPUT BUFFER
 *
 * Потомок открывает FIFO на чтение, родитель на запись и копирует файл
 * блоками по BUFFER байт. Ёмкость канала не трогаем: если блок больше
 * pipe-буфера, write просто режет его на несколько частей.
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

static int copy_stream(int from, int to, char *buffer, size_t size)
{
    ssize_t received;
    while ((received = read_some(from, buffer, size)) > 0)
        if (write_all(to, buffer, (size_t)received) == -1)
            return 1;
    return received == -1 ? 1 : 0;
}

static int transfer(int input, int output, size_t buffer_size)
{
    char *buffer = malloc(buffer_size);
    if (buffer == NULL) {
        perror("malloc");
        return 1;
    }

    char directory[] = "/tmp/ipc_fifo_XXXXXX";
    if (mkdtemp(directory) == NULL) {
        perror("mkdtemp");
        free(buffer);
        return 1;
    }

    char path[256];
    snprintf(path, sizeof(path), "%s/fifo", directory);
    if (mkfifo(path, 0600) == -1) {
        perror("mkfifo");
        free(buffer);
        rmdir(directory);
        return 1;
    }

    double started = now_seconds();
    pid_t child = fork();
    if (child == -1) {
        perror("fork");
        free(buffer);
        unlink(path);
        rmdir(directory);
        return 1;
    }

    if (child == 0) {
        close(input);
        int channel = open(path, O_RDONLY);
        if (channel == -1)
            _exit(1);
        int status = copy_stream(channel, output, buffer, buffer_size);
        close(channel);
        close(output);
        _exit(status);
    }

    close(output);
    int result = 0;
    int channel = open(path, O_WRONLY);
    if (channel == -1) {
        perror("open fifo");
        result = 1;
    } else {
        result = copy_stream(input, channel, buffer, buffer_size);
        close(channel);
    }

    if (wait_child(child) != 0)
        result = 1;

    unlink(path);
    rmdir(directory);
    free(buffer);

    if (result == 0)
        printf("mechanism=fifo\nbuffer=%zu\nseconds=%.6f\n",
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

    signal(SIGPIPE, SIG_IGN);

    int result = transfer(input, output, buffer_size);
    close(input);
    return result;
}