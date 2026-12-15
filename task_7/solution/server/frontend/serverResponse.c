#include "serverResponse.h"

#include "common/ipc/unixSocket.h"
#include "settings.h"

#include <errno.h>
#include <unistd.h>

int sendResponse(int socketFd, ServerReply reply, int fileFd)
{
    char header[REPLY_HEADER_CAPACITY];
    int length = formatReply(header, sizeof(header), reply);
    if (length < 0 || sendUnixStreamWithTimeout(socketFd, header, (size_t)length, SEND_TIMEOUT_MS) == -1)
        return -1;

    char chunk[64 * 1024];
    uint64_t remaining = reply.size;
    while (remaining > 0) {
        size_t size = remaining < sizeof(chunk) ? (size_t)remaining : sizeof(chunk);
        ssize_t count = read(fileFd, chunk, size);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0 || sendUnixStreamWithTimeout(socketFd, chunk, (size_t)count, SEND_TIMEOUT_MS) == -1)
            return -1;
        remaining -= (uint64_t)count;
    }
    return 0;
}
