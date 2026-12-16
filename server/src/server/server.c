#define _POSIX_C_SOURCE 200809L

#include "server/server.h"
#include "server/fifo.h"
#include "server/transfer.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    MAX_CLIENTS = 64,
    MAX_COMMAND_SIZE = 4096,
};

struct input {
    int fd;
    char line[MAX_COMMAND_SIZE + 1];
    size_t line_size;
    bool line_too_long;
};

struct client {
    struct input tx;
    int rx_fd;
};

struct registrations {
    struct client clients[MAX_CLIENTS];
    size_t count;
};

static const char command_delimiters[] = " \t";

static bool register_client(char* line,
                            struct client* client) {
    char* next;
    const char* command = strtok_r(line, command_delimiters, &next);
    if (command == NULL || strcmp(command, "REGISTER") != 0)
        return false;

    const char* tx_path = strtok_r(NULL, command_delimiters, &next);
    const char* rx_path = strtok_r(NULL, command_delimiters, &next);
    if (tx_path == NULL || rx_path == NULL || strtok_r(NULL, command_delimiters, &next) != NULL) {
        fputs("Usage: REGISTER <tx> <rx>\n", stderr);
        return false;
    }

    const int tx_fd = open_client_fifo(tx_path);
    if (tx_fd == -1)
        return false;
    if (tx_fd >= FD_SETSIZE) {
        fputs("Client TX descriptor exceeds the range supported by fd_set\n", stderr);
        close(tx_fd);
        return false;
    }

    const int rx_fd = open_client_fifo(rx_path);
    if (rx_fd == -1) {
        close(tx_fd);
        return false;
    }

    if (!write_all(rx_fd, "ACK\n", sizeof("ACK\n") - 1)) {
        perror("write ACK");
        close(rx_fd);
        close(tx_fd);
        return false;
    }

    *client = (struct client){
        .tx = {.fd = tx_fd},
        .rx_fd = rx_fd,
    };
    return true;
}

static bool read_input(struct input* input,
                       int rx_fd,
                       struct registrations* registrations) {
    char buffer[4096];
    const ssize_t bytes_read = read(input->fd, buffer, sizeof(buffer));
    if (bytes_read == -1) {
        if (errno == EINTR)
            return true;
        perror("read FIFO");
        return false;
    }
    if (bytes_read == 0)
        return false;

    for (ssize_t i = 0; i < bytes_read; ++i) {
        if (buffer[i] == '\n') {
            if (!input->line_too_long && memchr(input->line, '\0', input->line_size) == NULL) {
                input->line[input->line_size] = '\0';
                if (rx_fd != -1) {
                    if (strcmp(input->line, "DISCONNECT") == 0)
                        return false;
                    start_transfer(input->line, rx_fd);
                } else if (registrations->count == MAX_CLIENTS)
                    fputs("Client limit reached\n", stderr);
                else if (register_client(input->line, &registrations->clients[registrations->count]))
                    ++registrations->count;
            }
            input->line_size = 0;
            input->line_too_long = false;
        } else if (input->line_size < MAX_COMMAND_SIZE) {
            input->line[input->line_size++] = buffer[i];
        } else {
            input->line_too_long = true;
        }
    }

    return true;
}

static void close_client(const struct client* client) {
    close(client->rx_fd);
    close(client->tx.fd);
}

static void read_commands(int command_fd) {
    struct registrations registrations = {0};
    struct input commands = {.fd = command_fd};

    while (true) {
        // Rebuild the set because select leaves only ready descriptors in it.
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(command_fd, &read_fds);
        int max_fd = command_fd;
        for (size_t i = 0; i < registrations.count; ++i) {
            const int tx_fd = registrations.clients[i].tx.fd;
            FD_SET(tx_fd, &read_fds);
            if (tx_fd > max_fd)
                max_fd = tx_fd;
        }

        if (select(max_fd + 1, &read_fds, NULL, NULL, NULL) == -1) {
            if (errno == EINTR)
                continue;
            perror("select");
            break;
        }

        size_t i = 0;
        while (i < registrations.count) {
            struct client* client = &registrations.clients[i];
            if (FD_ISSET(client->tx.fd, &read_fds) && !read_input(&client->tx, client->rx_fd, &registrations)) {
                close_client(client);
                --registrations.count;
                *client = registrations.clients[registrations.count];
            } else {
                ++i;
            }
        }
        if (FD_ISSET(command_fd, &read_fds) && !read_input(&commands, -1, &registrations))
            break;
    }

    for (size_t i = 0; i < registrations.count; ++i)
        close_client(&registrations.clients[i]);
}

void run_server(const char* fifo_path) {
    if (mkfifo(fifo_path, S_IRUSR | S_IWUSR) == -1) {
        perror("mkfifo");
        return;
    }

    const int command_fd = open(fifo_path, O_RDWR);
    if (command_fd == -1) {
        perror("open");
    } else {
        if (command_fd >= FD_SETSIZE)
            fputs("FIFO descriptor exceeds the range supported by fd_set\n", stderr);
        else
            read_commands(command_fd);
        close(command_fd);
    }

    if (unlink(fifo_path) == -1)
        perror("unlink");
}
