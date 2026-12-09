#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

/*
 * Задание 2. Дуплексный канал на двух неименованных pipe.
 * Каждая порция данных идёт кадром: 4 байта длины + данные.
 * Кадр длины 0 — конец передачи.
 */

typedef struct {
    int input;
    int output;
} duplex;

static int duplex_create(duplex ends[2])
{
    int forward[2];
    int backward[2];

    if (pipe(forward) == -1)
        return -1;
    if (pipe(backward) == -1) {
        close(forward[0]);
        close(forward[1]);
        return -1;
    }

    ends[0] = (duplex){backward[0], forward[1]};
    ends[1] = (duplex){forward[0], backward[1]};
    return 0;
}

static void duplex_destroy(duplex *channel)
{
    close(channel->input);
    close(channel->output);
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

static int read_all(int fd, void *data, size_t size)
{
    char *bytes = data;
    size_t done = 0;

    while (done < size) {
        ssize_t received = read(fd, bytes + done, size - done);
        if (received == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (received == 0) {
            errno = EPIPE;
            return -1;
        }
        done += (size_t)received;
    }
    return 0;
}

static int duplex_send(duplex *channel, const void *data, uint32_t size)
{
    if (write_all(channel->output, &size, sizeof(size)) == -1)
        return -1;
    if (size > 0 && write_all(channel->output, data, size) == -1)
        return -1;
    return 0;
}

static int duplex_receive(duplex *channel, void *data, uint32_t capacity,
                          uint32_t *size)
{
    if (read_all(channel->input, size, sizeof(*size)) == -1)
        return -1;
    if (*size > capacity) {
        errno = EMSGSIZE;
        return -1;
    }
    if (*size > 0 && read_all(channel->input, data, *size) == -1)
        return -1;
    return 0;
}

/* Читает до want байт; меньше возвращает только в конце файла. */
static ssize_t read_block(int fd, void *data, size_t want)
{
    char *bytes = data;
    size_t done = 0;

    while (done < want) {
        ssize_t received = read(fd, bytes + done, want - done);
        if (received == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (received == 0)
            break;
        done += (size_t)received;
    }
    return (ssize_t)done;
}

static double now_seconds(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (double)tv.tv_sec + (double)tv.tv_usec / 1e6;
}

int main(int argc, char **argv)
{
    if (argc < 3 || argc > 4) {
        fprintf(stderr, "usage: %s INPUT OUTPUT [CHUNK]\n", argv[0]);
        return 1;
    }

    size_t chunk = 256 * 1024;
    if (argc == 4)
        chunk = (size_t)strtoul(argv[3], NULL, 10);
    if (chunk == 0) {
        fprintf(stderr, "bad chunk\n");
        return 1;
    }

    int input = open(argv[1], O_RDONLY);
    if (input == -1) {
        perror("open input");
        return 1;
    }

    struct stat info;
    if (fstat(input, &info) == -1) {
        perror("fstat");
        close(input);
        return 1;
    }

    int output = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (output == -1) {
        perror("open output");
        close(input);
        return 1;
    }

    char *buffer = malloc(chunk);
    if (buffer == NULL) {
        perror("malloc");
        close(input);
        close(output);
        return 1;
    }

    duplex ends[2];
    if (duplex_create(ends) == -1) {
        perror("pipe");
        free(buffer);
        close(input);
        close(output);
        return 1;
    }

    double started = now_seconds();

    pid_t child = fork();
    if (child == -1) {
        perror("fork");
        duplex_destroy(&ends[0]);
        duplex_destroy(&ends[1]);
        free(buffer);
        close(input);
        close(output);
        return 1;
    }

    if (child == 0) {
        close(input);
        close(output);
        duplex_destroy(&ends[0]);

        for (;;) {
            uint32_t size;
            if (duplex_receive(&ends[1], buffer, (uint32_t)chunk, &size) == -1) {
                perror("receive");
                _exit(1);
            }
            if (duplex_send(&ends[1], buffer, size) == -1) {
                perror("send");
                _exit(1);
            }
            if (size == 0)
                break;
        }

        duplex_destroy(&ends[1]);
        _exit(0);
    }

    duplex_destroy(&ends[1]);

    int result = 0;
    for (;;) {
        ssize_t received = read_block(input, buffer, chunk);
        if (received == -1) {
            perror("read input");
            result = 1;
            break;
        }
        if (received == 0)
            break;

        uint32_t sent = (uint32_t)received;
        uint32_t returned = 0;
        if (duplex_send(&ends[0], buffer, sent) == -1 ||
            duplex_receive(&ends[0], buffer, (uint32_t)chunk, &returned) == -1) {
            perror("transfer");
            result = 1;
            break;
        }
        if (returned != sent) {
            fprintf(stderr, "mismatch %u != %u\n", returned, sent);
            result = 1;
            break;
        }
        if (write_all(output, buffer, returned) == -1) {
            perror("write output");
            result = 1;
            break;
        }
    }

    if (result == 0) {
        uint32_t end = 0;
        if (duplex_send(&ends[0], buffer, 0) == -1 ||
            duplex_receive(&ends[0], buffer, (uint32_t)chunk, &end) == -1 ||
            end != 0) {
            perror("finish");
            result = 1;
        }
    }

    duplex_destroy(&ends[0]);
    close(input);
    close(output);

    int status;
    waitpid(child, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "child failed\n");
        result = 1;
    }

    double seconds = now_seconds() - started;
    if (result == 0) {
        double mib = (double)info.st_size / (1024.0 * 1024.0);
        printf("bytes=%lld\n", (long long)info.st_size);
        printf("chunk=%zu\n", chunk);
        printf("seconds=%.6f\n", seconds);
        printf("throughput=%.2f MiB/s\n", mib / seconds);
    }

    free(buffer);
    return result;
}