#define _POSIX_C_SOURCE 200809L

#include "discovery.h"
#include "monte_carlo.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static const char query[] = "DISCOVER";
static const char ready_prefix[] = "READY ";

static int64_t monotonic_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int open_discovery_listener(uint16_t port) {
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == -1)
        return -1;

    const int reuse = 1;
    const struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1 ||
        bind(fd, (const struct sockaddr*)&address, sizeof(address)) == -1) {
        const int error = errno;
        close(fd);
        errno = error;
        return -1;
    }
    return fd;
}

void reply_to_discovery(int fd,
                        uint16_t tcp_port) {
    char request[sizeof(query)];
    struct sockaddr_in peer;
    socklen_t peer_size = sizeof(peer);
    const ssize_t size = recvfrom(fd, request, sizeof(request), MSG_DONTWAIT, (struct sockaddr*)&peer, &peer_size);
    if (size != (ssize_t)(sizeof(query) - 1) || memcmp(request, query, sizeof(query) - 1) != 0)
        return;

    char response[32];
    const int length = snprintf(response, sizeof(response), "%s%u", ready_prefix, (unsigned int)tcp_port);
    if (sendto(fd, response, (size_t)length, 0, (const struct sockaddr*)&peer, peer_size) == -1)
        perror("send discovery reply");
}

static size_t add_worker(struct sockaddr_in* workers,
                         size_t count,
                         struct sockaddr_in peer) {
    for (size_t i = 0; i < count; ++i)
        if (workers[i].sin_addr.s_addr == peer.sin_addr.s_addr && workers[i].sin_port == peer.sin_port)
            return count;
    workers[count] = peer;
    return count + 1;
}

static ssize_t collect_workers(int fd,
                               struct sockaddr_in* workers,
                               size_t capacity) {
    const int64_t start = monotonic_ms();
    if (start == -1)
        return -1;
    const int64_t deadline = start + 750;
    struct pollfd input = {.fd = fd, .events = POLLIN};
    size_t count = 0;
    while (count < capacity) {
        const int64_t now = monotonic_ms();
        if (now == -1)
            return -1;
        if (now >= deadline)
            break;

        const int ready = poll(&input, 1, (int)(deadline - now));
        if (ready == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (ready == 0)
            break;
        if (!(input.revents & POLLIN)) {
            errno = EIO;
            return -1;
        }

        char response[32];
        struct sockaddr_in peer;
        socklen_t peer_size = sizeof(peer);
        const ssize_t size = recvfrom(fd, response, sizeof(response), MSG_DONTWAIT, (struct sockaddr*)&peer, &peer_size);
        if (size == -1) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            return -1;
        }
        if (size <= (ssize_t)(sizeof(ready_prefix) - 1) || (size_t)size >= sizeof(response) ||
            memchr(response, '\0', (size_t)size) != NULL)
            continue;
        response[size] = '\0';

        uint64_t tcp_port;
        if (strncmp(response, ready_prefix, sizeof(ready_prefix) - 1) != 0 ||
            !parse_uint64(response + sizeof(ready_prefix) - 1, &tcp_port) || tcp_port == 0 || tcp_port > UINT16_MAX)
            continue;

        peer.sin_port = htons((uint16_t)tcp_port);
        count = add_worker(workers, count, peer);
    }
    return (ssize_t)count;
}

ssize_t discover_workers(struct in_addr broadcast,
                         uint16_t port,
                         struct sockaddr_in* workers,
                         size_t capacity) {
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == -1)
        return -1;

    const int enabled = 1;
    const struct sockaddr_in destination = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
        .sin_addr = broadcast,
    };
    ssize_t count = -1;
    if (setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &enabled, sizeof(enabled)) == 0 &&
        sendto(fd, query, sizeof(query) - 1, 0, (const struct sockaddr*)&destination, sizeof(destination)) != -1)
        count = collect_workers(fd, workers, capacity);

    const int error = errno;
    close(fd);
    if (count == -1)
        errno = error;
    return count;
}
