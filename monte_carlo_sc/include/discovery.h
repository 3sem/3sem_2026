#ifndef DISCOVERY_H
#define DISCOVERY_H

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

enum {
    DEFAULT_DISCOVERY_PORT = 8123,
    MAX_WORKERS = 64,
};

int open_discovery_listener(uint16_t port);
void reply_to_discovery(int fd,
                        uint16_t tcp_port);
ssize_t discover_workers(struct in_addr broadcast,
                         uint16_t port,
                         struct sockaddr_in* workers,
                         size_t capacity);

#endif
