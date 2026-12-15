#define _POSIX_C_SOURCE 200809L

#include "serverResponse.h"

#include <errno.h>
#include <sys/socket.h>
#include <unistd.h>

int prepareResponse(ResponseState_t *response, ServerReply reply, int fileFd)
{
    *response = (ResponseState_t){ .fileFd = fileFd, .remaining = reply.size };
    int length = formatReply(response->header, sizeof(response->header), reply);
    if (length < 0) {
        resetResponse(response);
        return -1;
    }
    response->headerLength = (size_t)length;
    return 0;
}

bool hasPendingResponse(const ResponseState_t *response)
{
    return response->headerSent < response->headerLength || response->remaining > 0;
}

void resetResponse(ResponseState_t *response)
{
    if (response->fileFd >= 0)
        close(response->fileFd);
    *response = (ResponseState_t){ .fileFd = -1 };
}

ResponseStatus sendResponseStep(int socketFd, ResponseState_t *response)
{
    bool sendingHeader = response->headerSent < response->headerLength;
    ssize_t sent;
    if (sendingHeader) {
        sent = send(socketFd, response->header + response->headerSent,
                    response->headerLength - response->headerSent, MSG_NOSIGNAL);
    } else {
        char chunk[64 * 1024];
        size_t size = response->remaining < sizeof(chunk) ? response->remaining : sizeof(chunk);
        ssize_t count = pread(response->fileFd, chunk, size, response->offset);
        if (count < 0 && errno == EINTR)
            return RESPONSE_PENDING;
        if (count <= 0)
            return RESPONSE_ERROR;
        sent = send(socketFd, chunk, (size_t)count, MSG_NOSIGNAL);
    }
    if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return RESPONSE_PENDING;
    if (sent <= 0)
        return RESPONSE_ERROR;

    if (sendingHeader)
        response->headerSent += (size_t)sent;
    else {
        response->offset += sent;
        response->remaining -= (uint64_t)sent;
    }
    if (hasPendingResponse(response))
        return RESPONSE_PENDING;
    return RESPONSE_DONE;
}
