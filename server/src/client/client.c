#define _POSIX_C_SOURCE 200809L

#include "client/client.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool send_command(const char* fifo_path,
                         const char* command) {
    const int fd = open(fifo_path, O_WRONLY | O_NONBLOCK);
    if (fd == -1) {
        perror(fifo_path);
        return false;
    }

    struct stat status;
    bool sent = false;
    if (fstat(fd, &status) == -1) {
        perror(fifo_path);
    } else if (!S_ISFIFO(status.st_mode)) {
        fprintf(stderr, "%s: expected a FIFO\n", fifo_path);
    } else {
        const size_t size = strlen(command);
        ssize_t written;
        do {
            written = write(fd, command, size);
        } while (written == -1 && errno == EINTR);

        if (written == -1)
            perror(fifo_path);
        else if ((size_t)written != size)
            fprintf(stderr, "%s: incomplete command\n", fifo_path);
        else
            sent = true;
    }

    close(fd);
    return sent;
}

static bool wait_for_ack(FILE* rx) {
    struct pollfd registration = {.fd = fileno(rx), .events = POLLIN};
    int ready;
    do {
        ready = poll(&registration, 1, 5000);
    } while (ready == -1 && errno == EINTR);

    if (ready == -1) {
        perror("poll ACK");
        return false;
    }

    char ack[16];
    if (ready == 0 || !(registration.revents & POLLIN) || fgets(ack, sizeof(ack), rx) == NULL || strcmp(ack, "ACK\n") != 0) {
        fputs("Server did not acknowledge registration\n", stderr);
        return false;
    }
    return true;
}

static bool receive_file(FILE* rx,
                         FILE* output) {
    char header[64];
    if (fgets(header, sizeof(header), rx) == NULL) {
        fputs("Could not read the file response\n", stderr);
        return false;
    }
    if (strcmp(header, "ERR\n") == 0) {
        fputs("Server could not send the requested file\n", stderr);
        return false;
    }
    if (strncmp(header, "OK ", 3) != 0 || header[3] < '0' || header[3] > '9') {
        fputs("Invalid file response\n", stderr);
        return false;
    }

    char* end;
    errno = 0;
    uintmax_t remaining = strtoumax(header + 3, &end, 10);
    if (errno == ERANGE || strcmp(end, "\n") != 0) {
        fputs("Invalid file size\n", stderr);
        return false;
    }

    char buffer[4096];
    bool success = true;
    while (remaining > 0) {
        const size_t chunk_size = remaining < sizeof(buffer) ? (size_t)remaining : sizeof(buffer);
        if (fread(buffer, 1, chunk_size, rx) != chunk_size) {
            fputs("File response ended before the advertised size\n", stderr);
            return false;
        }
        // Drain the response before disconnecting if the output write fails.
        if (success && fwrite(buffer, 1, chunk_size, output) != chunk_size) {
            perror("write output file");
            success = false;
        }
        remaining -= chunk_size;
    }
    return success;
}

static bool download(const char* command_fifo,
                     const char* request,
                     const char* tx_path,
                     const char* rx_path,
                     FILE* output) {
    const int rx_fd = open(rx_path, O_RDWR);
    if (rx_fd == -1) {
        perror(rx_path);
        return false;
    }
    FILE* rx = fdopen(rx_fd, "r");
    if (rx == NULL) {
        perror("fdopen RX");
        close(rx_fd);
        return false;
    }

    char registration[128];
    const int size = snprintf(registration, sizeof(registration), "REGISTER %s %s\n", tx_path, rx_path);
    bool success = false;
    if (size > 0 && (size_t)size < sizeof(registration) && send_command(command_fifo, registration) && wait_for_ack(rx)) {
        success = send_command(tx_path, request) && receive_file(rx, output);
        send_command(tx_path, "DISCONNECT\n");
    }
    fclose(rx);
    return success;
}

static bool run_client(const char* command_fifo,
                       const char* request,
                       FILE* output) {
    char directory[] = "/tmp/task7-client-XXXXXX";
    if (mkdtemp(directory) == NULL) {
        perror("mkdtemp");
        return false;
    }

    char tx_path[sizeof(directory) + sizeof("/tx") - 1];
    char rx_path[sizeof(directory) + sizeof("/rx") - 1];
    snprintf(tx_path, sizeof(tx_path), "%s/tx", directory);
    snprintf(rx_path, sizeof(rx_path), "%s/rx", directory);

    bool success = false;
    if (mkfifo(tx_path, S_IRUSR | S_IWUSR) == -1)
        perror(tx_path);
    else if (mkfifo(rx_path, S_IRUSR | S_IWUSR) == -1)
        perror(rx_path);
    else
        success = download(command_fifo, request, tx_path, rx_path, output);

    unlink(rx_path);
    unlink(tx_path);
    rmdir(directory);
    return success;
}

bool download_file(const char* command_fifo,
                   const char* filename,
                   const char* output_path) {
    char request[4097];
    const int size = snprintf(request, sizeof(request), "GET %s\n", filename);
    if (size < 0 || (size_t)size >= sizeof(request) || filename[0] == '\0' || strpbrk(filename, " \t\r\n") != NULL) {
        fputs("Invalid filename\n", stderr);
        return false;
    }

    FILE* output = fopen(output_path, "wbx");
    if (output == NULL) {
        perror(output_path);
        return false;
    }

    bool success = run_client(command_fifo, request, output);
    if (fclose(output) == EOF) {
        perror(output_path);
        success = false;
    }
    if (!success)
        unlink(output_path);
    return success;
}
