#ifndef UNIX_SOCKET_H
#define UNIX_SOCKET_H

#include <stddef.h>

int openUnixStreamListener(const char *path, int backlog);
int connectUnixStream(const char *path);
/* Blocking socket: return 0 after sending size bytes, or -1 with errno set. */
int sendUnixStream(int fd, const void *data, size_t size);

#endif
