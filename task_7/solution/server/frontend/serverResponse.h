#ifndef SERVER_RESPONSE_H
#define SERVER_RESPONSE_H

#include "requestProtocol.h"

#include <stdbool.h>
#include <sys/types.h>

typedef struct {
    char header[REPLY_HEADER_CAPACITY];
    size_t headerLength;
    size_t headerSent;
    int fileFd;
    off_t offset;
    uint64_t remaining;
} ResponseState_t;

typedef enum {
    RESPONSE_ERROR = -1,
    RESPONSE_PENDING,
    RESPONSE_DONE
} ResponseStatus;

/* Takes ownership of fileFd, including on failure. */
int prepareResponse(ResponseState_t *response, ServerReply reply, int fileFd);
bool hasPendingResponse(const ResponseState_t *response);
/* One send attempt per writable event. The caller owns socketFd. */
ResponseStatus sendResponseStep(int socketFd, ResponseState_t *response);
void resetResponse(ResponseState_t *response);

#endif
