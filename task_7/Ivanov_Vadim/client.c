#define _POSIX_C_SOURCE 200809L
#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static volatile sig_atomic_t interrupted;

static void stop_client(int signal_number)
{
    (void)signal_number;
    interrupted = 1;
}

static int read_line(int descriptor, char *line)
{
    for (size_t position = 0; position < LINE_SIZE; ++position) {
        if (interrupted || read_data(descriptor, line + position, 1) != 1)
            return -1;
        if (line[position] == '\n') {
            line[position] = '\0';
            return 0;
        }
    }
    return -1;
}

static int save_file(int rx, const char *path, uintmax_t remaining)
{
    char *temporary = malloc(strlen(path) + sizeof(".part.XXXXXX"));
    if (!temporary)
        return -1;
    sprintf(temporary, "%s.part.XXXXXX", path);
    int output = mkstemp(temporary);
    if (output == -1) {
        perror(path);
        free(temporary);
        return -1;
    }
    char buffer[BLOCK_SIZE];
    int result = 0;
    while (remaining > 0) {
        size_t size = remaining < BLOCK_SIZE ? (size_t)remaining : BLOCK_SIZE;
        ssize_t count = read_data(rx, buffer, size);
        if (interrupted || count <= 0 || write_all(output, buffer, (size_t)count) == -1) {
            result = -1;
            break;
        }
        remaining -= (uintmax_t)count;
    }
    if (close(output) == -1)
        result = -1;
    if (!result && rename(temporary, path) == -1) {
        perror(path);
        result = -1;
    }
    if (result)
        unlink(temporary);
    free(temporary);
    return result;
}

static int download(int tx, int rx, const char *filename, const char *path)
{
    char line[LINE_SIZE];
    int length = snprintf(line, sizeof(line), "GET %s\n", filename);
    if (length < 0 || length >= LINE_SIZE || strchr(filename, '\n')) {
        fprintf(stderr, "Invalid filename\n");
        return 1;
    }
    if (write_all(tx, line, (size_t)length) == -1 || read_line(rx, line) == -1)
        return -1;
    if (!strcmp(line, "ERR")) {
        fprintf(stderr, "Cannot get %s\n", filename);
        return 1;
    }
    uintmax_t size;
    if (sscanf(line, "OK %ju", &size) != 1 || save_file(rx, path, size) == -1)
        return -1;
    printf("%s -> %s (%ju bytes)\n", filename, path, size);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 4 || argc % 2 != 0) {
        fprintf(stderr, "Usage: %s COMMAND_FIFO FILE OUTPUT [FILE OUTPUT ...]\n", argv[0]);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    struct sigaction action = {.sa_handler = stop_client};
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    char directory[] = "/tmp/kt7_XXXXXX";
    if (!mkdtemp(directory)) {
        perror("mkdtemp");
        return 1;
    }
    char tx_path[64];
    char rx_path[64];
    snprintf(tx_path, sizeof(tx_path), "%s/tx", directory);
    snprintf(rx_path, sizeof(rx_path), "%s/rx", directory);
    int control = -1;
    int tx = -1;
    int rx = -1;
    int keep_open = -1;
    int result = 1;
    if (mkfifo(tx_path, 0600) == -1 || mkfifo(rx_path, 0600) == -1) {
        perror("mkfifo");
        goto cleanup;
    }
    control = open_fifo(argv[1], O_WRONLY);
    rx = open_fifo(rx_path, O_RDONLY);
    keep_open = open_fifo(rx_path, O_WRONLY);
    if (control < 0 || rx < 0 || keep_open < 0) {
        fprintf(stderr, "Cannot open FIFOs. Check the server and command path.\n");
        goto cleanup;
    }
    char line[LINE_SIZE];
    int length = snprintf(line, sizeof(line), "REGISTER %s %s\n", tx_path, rx_path);
    if (write_all(control, line, (size_t)length) == -1 ||
        read_line(rx, line) == -1 || strcmp(line, "ACK")) {
        fprintf(stderr, "Registration failed\n");
        goto cleanup;
    }
    close(keep_open);
    keep_open = -1;
    tx = open_fifo(tx_path, O_WRONLY);
    if (tx < 0) {
        perror("open tx");
        goto cleanup;
    }
    result = 0;
    for (int index = 2; index < argc; index += 2) {
        int status = download(tx, rx, argv[index], argv[index + 1]);
        if (status != 0)
            result = 1;
        if (status == -1 || interrupted) {
            fprintf(stderr, "Transfer interrupted\n");
            result = 1;
            break;
        }
    }
    write_all(tx, "QUIT\n", 5);

cleanup:
    if (control >= 0)
        close(control);
    if (tx >= 0)
        close(tx);
    if (rx >= 0)
        close(rx);
    if (keep_open >= 0)
        close(keep_open);
    unlink(tx_path);
    unlink(rx_path);
    rmdir(directory);
    return result;
}
