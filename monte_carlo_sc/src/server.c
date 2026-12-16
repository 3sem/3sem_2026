#define _POSIX_C_SOURCE 200809L

#include "monte_carlo.h"
#include "discovery.h"

#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool parse_request(char* line,
                          uint64_t* points,
                          uint32_t* seed) {
    char* next;
    const char* command = strtok_r(line, " ", &next);
    if (command == NULL || strcmp(command, "CALC") != 0)
        return false;

    const char* point_count = strtok_r(NULL, " ", &next);
    const char* seed_text = strtok_r(NULL, " ", &next);
    uint64_t seed_number;
    if (!parse_uint64(point_count, points) || *points == 0 || !parse_uint64(seed_text, &seed_number) ||
        seed_number > UINT32_MAX || strtok_r(NULL, " ", &next) != NULL)
        return false;

    *seed = (uint32_t)seed_number;
    return true;
}

static void handle_connection(int connection) {
    FILE* request = fdopen(connection, "r");
    if (request == NULL) {
        perror("fdopen");
        close(connection);
        return;
    }

    char line[128];
    uint64_t points;
    uint32_t seed;
    char* newline = NULL;
    if (fgets(line, sizeof(line), request) != NULL)
        newline = strchr(line, '\n');

    int written;
    if (newline != NULL) {
        *newline = '\0';
        if (parse_request(line, &points, &seed))
            written = dprintf(connection, "OK %" PRIu64 "\n", count_hits(points, seed));
        else
            written = dprintf(connection, "ERR\n");
    } else {
        written = dprintf(connection, "ERR\n");
    }
    if (written == -1)
        perror("send response");
    fclose(request);
}

int main(int argc,
         char* argv[]) {
    uint64_t port;
    uint64_t discovery_port = DEFAULT_DISCOVERY_PORT;
    if ((argc != 2 && argc != 3) || !parse_uint64(argv[1], &port) || port == 0 || port > UINT16_MAX ||
        (argc == 3 && (!parse_uint64(argv[2], &discovery_port) || discovery_port == 0 || discovery_port > UINT16_MAX))) {
        fprintf(stderr, "Usage: %s <tcp-port> [udp-port]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal SIGPIPE");
        return EXIT_FAILURE;
    }

    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    const int reuse = 1;
    const struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons((uint16_t)port),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1 ||
        bind(listener, (const struct sockaddr*)&address, sizeof(address)) == -1 || listen(listener, 8) == -1) {
        perror("start TCP listener");
        close(listener);
        return EXIT_FAILURE;
    }

    const int discovery_fd = open_discovery_listener((uint16_t)discovery_port);
    if (discovery_fd == -1) {
        perror("start UDP listener");
        close(listener);
        return EXIT_FAILURE;
    }

    struct pollfd inputs[] = {
        {.fd = discovery_fd, .events = POLLIN},
        {.fd = listener, .events = POLLIN},
    };
    while (true) {
        if (poll(inputs, 2, -1) == -1) {
            if (errno == EINTR)
                continue;
            perror("poll");
            break;
        }
        if (inputs[0].revents & POLLIN)
            reply_to_discovery(discovery_fd, (uint16_t)port);
        if (inputs[1].revents & POLLIN) {
            const int connection = accept(listener, NULL, NULL);
            if (connection == -1) {
                if (errno == EINTR)
                    continue;
                perror("accept");
                break;
            }
            handle_connection(connection);
        }
    }

    close(discovery_fd);
    close(listener);
    return EXIT_FAILURE;
}
