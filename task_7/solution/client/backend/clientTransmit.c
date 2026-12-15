#include "clientTransmit.h"

#include "clientHandler.h"
#include "common/ipc/unixSocket.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static bool readReplyHeader(int socketFd, char *header, size_t capacity);

int sendCommand(int socketFd, ServerRequest request)
{
    const char *argument = request.argument ? request.argument : "";
    bool hasArgument = *argument != '\0';

    for (size_t i = 0; i < commandCount; ++i) {
        const CommandDescription *description = &commandTable[i];
        if (description->command != request.command)
            continue;
        if (description->requiresArgument != hasArgument || strchr(argument, '\n') != NULL)
            break;

        char line[MAX_COMMAND_LENGTH + 2];
        int length = snprintf(line, sizeof(line), "%s%s%s\n",
                              description->name, hasArgument ? " " : "", argument);
        if (length < 0)
            return -1;
        if ((size_t)length >= sizeof(line)) {
            errno = EMSGSIZE;
            return -1;
        }
        
        return sendUnixStream(socketFd, line, (size_t)length);
    }

    errno = EINVAL;
    return -1;
}

int receiveReply(int socketFd, ServerRequest request)
{
    char header[REPLY_HEADER_CAPACITY];
    ServerReply reply;
    if (!readReplyHeader(socketFd, header, sizeof(header)) ||
        !parseReply(header, &reply)) {
        fprintf(stderr, "Missing or invalid server reply\n");
        return -1;
    }
    if (reply.code != REPLY_OK) {
        fprintf(stderr, "%s\n", header);
        return 1;
    }
    ReplyHandler handler = getReplyHandler(request.command);
    if (!handler) {
        fprintf(stderr, "No reply handler for command %d\n", (int)request.command);
        return -1;
    }
    const ReplyContext context = {
        .request = request,
        .reply = reply,
        .socketFd = socketFd
    };
    return handler(&context);
}

static bool readReplyHeader(int socketFd, char *header, size_t capacity)
{
    size_t used = 0;
    while (used < capacity) {
        /* The same receive buffer may already contain binary payload. */
        char *next = header + used;
        ssize_t available = recv(socketFd, next, capacity - used, MSG_PEEK);
        if (available == -1 && errno == EINTR)
            continue;
        if (available <= 0)
            return false;

        char *newline = memchr(next, '\n', (size_t)available);
        size_t size = newline ? (size_t)(newline - next) + 1 : (size_t)available;
        ssize_t count = recv(socketFd, next, size, 0);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0 || memchr(next, '\0', (size_t)count))
            return false;

        used += (size_t)count;
        if (header[used - 1] == '\n') {
            header[used - 1] = '\0';
            return true;
        }
    }
    return false;
}
