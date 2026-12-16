#define _POSIX_C_SOURCE 200809L

#include "monte_carlo.h"
#include "discovery.h"

#include <arpa/inet.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool read_hits(int connection,
                      uint64_t points,
                      uint64_t* hits) {
    FILE* response = fdopen(connection, "r");
    if (response == NULL) {
        perror("fdopen");
        close(connection);
        return false;
    }

    char line[128];
    char* newline = NULL;
    if (fgets(line, sizeof(line), response) != NULL)
        newline = strchr(line, '\n');
    fclose(response);

    if (newline != NULL) {
        *newline = '\0';
        if (strcmp(line, "ERR") == 0) {
            fputs("Server rejected the calculation\n", stderr);
            return false;
        }
        if (strncmp(line, "OK ", 3) == 0 && parse_uint64(line + 3, hits) && *hits <= points)
            return true;
    }

    fputs("Invalid calculation response\n", stderr);
    return false;
}

static int send_job(const struct sockaddr_in* address,
                    uint64_t points,
                    uint32_t seed) {
    const int connection = socket(AF_INET, SOCK_STREAM, 0);
    if (connection == -1) {
        perror("socket");
        return -1;
    }
    if (connect(connection, (const struct sockaddr*)address, sizeof(*address)) == -1) {
        perror("connect");
        close(connection);
        return -1;
    }
    if (dprintf(connection, "CALC %" PRIu64 " %" PRIu32 "\n", points, seed) == -1) {
        perror("send request");
        close(connection);
        return -1;
    }
    return connection;
}

static bool run_jobs(const struct sockaddr_in* workers,
                     size_t worker_count,
                     uint64_t points,
                     uint32_t seed,
                     uint64_t* total_hits) {
    struct {
        int fd;
        uint64_t points;
    } jobs[MAX_WORKERS];
    const uint64_t base = points / worker_count;
    const uint64_t extra = points % worker_count;

    size_t sent = 0;
    for (; sent < worker_count; ++sent) {
        jobs[sent].points = base + (sent < extra);
        jobs[sent].fd = send_job(&workers[sent], jobs[sent].points, (uint32_t)(seed + sent));
        if (jobs[sent].fd == -1)
            break;
    }

    bool success = sent == worker_count;
    *total_hits = 0;
    for (size_t i = 0; i < sent; ++i) {
        if (!success) {
            close(jobs[i].fd);
            continue;
        }
        uint64_t hits;
        success = read_hits(jobs[i].fd, jobs[i].points, &hits);
        if (success)
            *total_hits += hits;
    }
    return success;
}

int main(int argc,
         char* argv[]) {
    const bool discovery = argc > 1 && strcmp(argv[1], "--discover") == 0;
    uint64_t port;
    uint64_t points;
    uint64_t seed;
    if ((argc != 5 && !(discovery && argc == 6)) || !parse_uint64(argv[2], &port) || port == 0 || port > UINT16_MAX ||
        !parse_uint64(argv[3], &points) || points == 0 || !parse_uint64(argv[4], &seed) || seed > UINT32_MAX) {
        fprintf(stderr,
                "Usage: %s <IPv4 address> <tcp-port> <points> <seed>\n"
                "       %s --discover <udp-port> <points> <seed> [broadcast IPv4]\n",
                argv[0], argv[0]);
        return EXIT_FAILURE;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal SIGPIPE");
        return EXIT_FAILURE;
    }

    struct sockaddr_in workers[MAX_WORKERS];
    size_t worker_count = 1;
    if (discovery) {
        struct in_addr broadcast = {.s_addr = htonl(INADDR_BROADCAST)};
        if (argc == 6 && inet_pton(AF_INET, argv[5], &broadcast) != 1) {
            fputs("Invalid broadcast address\n", stderr);
            return EXIT_FAILURE;
        }
        const ssize_t found = discover_workers(broadcast, (uint16_t)port, workers, MAX_WORKERS);
        if (found == -1) {
            perror("discover servers");
            return EXIT_FAILURE;
        }
        if (found == 0) {
            fputs("No workers responded to discovery\n", stderr);
            return EXIT_FAILURE;
        }
        worker_count = points < (uint64_t)found ? (size_t)points : (size_t)found;
    } else {
        workers[0] = (struct sockaddr_in){.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
        if (inet_pton(AF_INET, argv[1], &workers[0].sin_addr) != 1) {
            fputs("Invalid IPv4 address\n", stderr);
            return EXIT_FAILURE;
        }
    }

    uint64_t hits;
    if (!run_jobs(workers, worker_count, points, (uint32_t)seed, &hits))
        return EXIT_FAILURE;
    if (discovery)
        printf("workers=%zu\n", worker_count);
    printf("hits=%" PRIu64 " points=%" PRIu64 " estimate=%.9f\n", hits, points, (double)hits / (double)points);
    return EXIT_SUCCESS;
}
