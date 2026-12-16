#define _POSIX_C_SOURCE 200809L

#include "server/transfer.h"
#include "server/fifo.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct transfer {
    int rx_fd;
    bool requested_sample;
};

static const char command_delimiters[] = " \t";
static const char sample_name[] = "sample.txt";

static void send_error(int rx_fd) {
    if (!write_all(rx_fd, "ERR\n", sizeof("ERR\n") - 1))
        perror("write ERR");
}

static void send_sample(int rx_fd,
                        int file_fd,
                        off_t file_size) {
    char header[64];
    const int header_size = snprintf(header, sizeof(header), "OK %jd\n", (intmax_t)file_size);
    if (header_size < 0 || (size_t)header_size >= sizeof(header)) {
        send_error(rx_fd);
        return;
    }
    if (!write_all(rx_fd, header, (size_t)header_size)) {
        perror("write file header");
        return;
    }

    char buffer[4096];
    off_t remaining = file_size;
    while (remaining > 0) {
        const size_t chunk_size = remaining < (off_t)sizeof(buffer) ? (size_t)remaining : sizeof(buffer);
        const ssize_t bytes_read = read(file_fd, buffer, chunk_size);
        if (bytes_read == -1 && errno == EINTR)
            continue;
        if (bytes_read == -1) {
            perror("read sample.txt");
            return;
        }
        if (bytes_read == 0) {
            fputs("sample.txt ended before the advertised size\n", stderr);
            return;
        }
        if (!write_all(rx_fd, buffer, (size_t)bytes_read)) {
            perror("write sample.txt");
            return;
        }
        remaining -= bytes_read;
    }
}

static void* transfer_file(void* argument) {
    struct transfer* transfer = argument;
    const int rx_fd = transfer->rx_fd;
    const bool requested_sample = transfer->requested_sample;
    free(transfer);

    const int file_fd = requested_sample ? open(sample_name, O_RDONLY | O_NONBLOCK) : -1;
    struct stat status;
    if (file_fd != -1 && fstat(file_fd, &status) == 0 && S_ISREG(status.st_mode))
        send_sample(rx_fd, file_fd, status.st_size);
    else
        send_error(rx_fd);

    if (file_fd != -1)
        close(file_fd);
    close(rx_fd);
    return NULL;
}

void start_transfer(char* line,
                    int rx_fd) {
    char* next;
    const char* command = strtok_r(line, command_delimiters, &next);
    const char* filename = strtok_r(NULL, command_delimiters, &next);
    const bool requested_sample = command != NULL && strcmp(command, "GET") == 0 && filename != NULL &&
                                  strcmp(filename, sample_name) == 0 && strtok_r(NULL, command_delimiters, &next) == NULL;

    struct transfer* transfer = malloc(sizeof(*transfer));
    if (transfer == NULL) {
        send_error(rx_fd);
        return;
    }
    transfer->requested_sample = requested_sample;
    transfer->rx_fd = dup(rx_fd);
    if (transfer->rx_fd == -1) {
        free(transfer);
        send_error(rx_fd);
        return;
    }

    pthread_t thread;
    const int error = pthread_create(&thread, NULL, transfer_file, transfer);
    if (error != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(error));
        close(transfer->rx_fd);
        free(transfer);
        send_error(rx_fd);
        return;
    }
    pthread_detach(thread);
}
