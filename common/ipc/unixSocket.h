#ifndef UNIX_SOCKET_H
#define UNIX_SOCKET_H

#include <stddef.h>

int openUnixStreamListener(const char *path, int backlog);
int connectUnixStream(const char *path);
int sendUnixStream(int fd, const void *data, size_t size);
/* Wait up to timeoutMs for writability whenever the socket fills up. */
int sendUnixStreamWithTimeout(int fd, const void *data, size_t size, int timeoutMs);

#endif
