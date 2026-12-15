#define _POSIX_C_SOURCE 200809L
#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_CLIENTS 64

typedef struct {
    char data[LINE_SIZE];
    size_t used;
} Input;

typedef struct {
    int tx;
    int rx;
    Input requests;
    char filename[LINE_SIZE];
    pthread_t thread;
    int busy;
    int failed;
    time_t last_request;
} Client;

static Client clients[MAX_CLIENTS];
static int directory;
static int completed[2];
static volatile sig_atomic_t stopping;

static void stop_server(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static void disconnect(Client *client)
{
    close(client->tx);
    close(client->rx);
    *client = (Client){.tx = -1, .rx = -1};
}

static int fill_input(int descriptor, Input *input)
{
    ssize_t count = read(descriptor, input->data + input->used,
                         sizeof(input->data) - input->used);
    if (count < 0 && (errno == EAGAIN || errno == EINTR))
        return 0;
    if (count <= 0)
        return -1;
    input->used += (size_t)count;
    return 0;
}

static int next_line(Input *input, char *line)
{
    char *end = memchr(input->data, '\n', input->used);
    if (!end)
        return 0;
    size_t length = (size_t)(end - input->data);
    memcpy(line, input->data, length);
    line[length] = '\0';
    input->used -= length + 1;
    memmove(input->data, end + 1, input->used);
    return 1;
}

static void register_client(char *line)
{
    char *method = strtok(line, " ");
    char *tx_path = strtok(NULL, " ");
    char *rx_path = strtok(NULL, " ");
    if (!method || strcmp(method, "REGISTER") || !tx_path || !rx_path ||
        strtok(NULL, " ") || !strcmp(tx_path, rx_path))
        return;

    int rx = open_fifo(rx_path, O_RDWR);
    if (rx == -1)
        return;
    int index = 0;
    while (index < MAX_CLIENTS && clients[index].tx >= 0)
        ++index;
    int tx = index < MAX_CLIENTS ? open_fifo(tx_path, O_RDWR) : -1;
    if (tx < 0 || tx >= FD_SETSIZE) {
        if (write(rx, "ERR\n", 4) != 4)
            perror("registration reply");
        if (tx >= 0)
            close(tx);
        close(rx);
        return;
    }
    Client *client = &clients[index];
    *client = (Client){.tx = tx, .rx = rx, .last_request = time(NULL)};
    if (write(rx, "ACK\n", 4) != 4)
        disconnect(client);
}

static int send_file(Client *client)
{
    int source = openat(directory, client->filename, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    struct stat info;
    if (source < 0 || fstat(source, &info) == -1 || !S_ISREG(info.st_mode)) {
        if (source >= 0)
            close(source);
        return write_all(client->rx, "ERR\n", 4);
    }

    char header[64];
    int length = snprintf(header, sizeof(header), "OK %jd\n", (intmax_t)info.st_size);
    int result = write_all(client->rx, header, (size_t)length);
    char buffer[BLOCK_SIZE];
    off_t remaining = info.st_size;
    while (result == 0 && remaining > 0 && !stopping) {
        size_t size = remaining < BLOCK_SIZE ? (size_t)remaining : BLOCK_SIZE;
        ssize_t count = read_data(source, buffer, size);
        if (count <= 0) {
            result = -1;
            break;
        }
        result = write_all(client->rx, buffer, (size_t)count);
        remaining -= count;
    }
    if (remaining > 0)
        result = -1;
    close(source);
    return result;
}

static void *transfer(void *argument)
{
    Client *client = argument;
    client->failed = send_file(client) == -1;
    unsigned char index = (unsigned char)(client - clients);
    write_all(completed[1], &index, 1);
    return NULL;
}

static void handle_requests(Client *client)
{
    char line[LINE_SIZE];
    while (next_line(&client->requests, line)) {
        client->last_request = time(NULL);
        if (!strcmp(line, "QUIT")) {
            disconnect(client);
            return;
        }
        if (!strncmp(line, "GET ", 4) && line[4] && !strchr(line + 4, '/') &&
            strcmp(line + 4, ".") && strcmp(line + 4, "..")) {
            strcpy(client->filename, line + 4);
            if (pthread_create(&client->thread, NULL, transfer, client) == 0) {
                client->busy = 1;
                return;
            }
        }
        if (write(client->rx, "ERR\n", 4) != 4) {
            disconnect(client);
            return;
        }
    }
    if (client->requests.used == LINE_SIZE)
        disconnect(client);
}

static void finish_transfers(void)
{
    unsigned char indices[MAX_CLIENTS];
    ssize_t count = read(completed[0], indices, sizeof(indices));
    for (ssize_t position = 0; position < count; ++position) {
        Client *client = &clients[indices[position]];
        pthread_join(client->thread, NULL);
        client->busy = 0;
        client->last_request = time(NULL);
        if (client->failed)
            disconnect(client);
        else
            handle_requests(client);
    }
}

static int serve(int control)
{
    Input registrations = {0};
    while (!stopping) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(control, &readable);
        FD_SET(completed[0], &readable);
        int highest = control > completed[0] ? control : completed[0];
        time_t now = time(NULL);
        for (int index = 0; index < MAX_CLIENTS; ++index) {
            Client *client = &clients[index];
            if (client->tx < 0 || client->busy)
                continue;
            if (now - client->last_request > 60) {
                disconnect(client);
                continue;
            }
            FD_SET(client->tx, &readable);
            if (client->tx > highest)
                highest = client->tx;
        }
        struct timeval timeout = {.tv_sec = 1};
        int ready = select(highest + 1, &readable, NULL, NULL, &timeout);
        if (ready == -1) {
            if (errno == EINTR)
                continue;
            perror("select");
            return 1;
        }
        if (!ready)
            continue;

        for (int index = 0; index < MAX_CLIENTS; ++index) {
            Client *client = &clients[index];
            if (client->tx >= 0 && !client->busy && FD_ISSET(client->tx, &readable)) {
                if (fill_input(client->tx, &client->requests) == -1)
                    disconnect(client);
                else
                    handle_requests(client);
            }
        }
        if (FD_ISSET(completed[0], &readable))
            finish_transfers();
        if (FD_ISSET(control, &readable)) {
            if (fill_input(control, &registrations) == -1)
                return 1;
            char line[LINE_SIZE];
            while (next_line(&registrations, line))
                register_client(line);
            if (registrations.used == LINE_SIZE)
                registrations.used = 0;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s COMMAND_FIFO DIRECTORY\n", argv[0]);
        return 1;
    }
    directory = open(argv[2], O_RDONLY | O_DIRECTORY);
    if (directory < 0 || pipe(completed) == -1) {
        perror("server setup");
        return 1;
    }
    for (int index = 0; index < MAX_CLIENTS; ++index)
        clients[index].tx = -1;
    signal(SIGPIPE, SIG_IGN);
    struct sigaction action = {.sa_handler = stop_server};
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    if (mkfifo(argv[1], 0600) == -1) {
        perror("mkfifo");
        return 1;
    }
    int control = open_fifo(argv[1], O_RDWR);
    int result = 1;
    if (control < 0 || control >= FD_SETSIZE || completed[0] >= FD_SETSIZE)
        fprintf(stderr, "Cannot monitor command FIFO or completion pipe\n");
    else
        result = serve(control);
    unlink(argv[1]);
    if (control >= 0)
        close(control);
    for (int index = 0; index < MAX_CLIENTS; ++index) {
        Client *client = &clients[index];
        if (client->busy)
            pthread_join(client->thread, NULL);
        if (client->tx >= 0)
            disconnect(client);
    }
    close(completed[0]);
    close(completed[1]);
    close(directory);
    return result;
}
