#define _POSIX_C_SOURCE 200809L

#include "serverHandler.h"

#include "common/fileBuffer.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

typedef CommandResult_t (*RequestHandler)(ServerRequest request);

static CommandResult_t handleGet(ServerRequest request);
static CommandResult_t commandError(ServerReplyCode code);

static const RequestHandler requestHandlers[] = {
    [COM_GET] = handleGet,
};

static RequestHandler getRequestHandler(ServerCommand command)
{
    if ((size_t)command >= sizeof(requestHandlers) / sizeof(requestHandlers[0]))
        return NULL;
    return requestHandlers[command];
}

CommandResult_t handleRequest(ServerRequest request)
{
    if (request.command == COM_INVALID && request.argument)
        return commandError(REPLY_INVALID_ARGUMENT);

    RequestHandler handler = getRequestHandler(request.command);
    if (!handler)
        return commandError(REPLY_UNKNOWN_COMMAND);
    return handler(request);
}

static CommandResult_t commandError(ServerReplyCode code)
{
    return (CommandResult_t){ .reply.code = code, .fileFd = -1 };
}

static CommandResult_t handleGet(ServerRequest request)
{
    const char *name = request.argument;
    if (!validFileName(name))
        return commandError(REPLY_INVALID_ARGUMENT);

    int fd = open(name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd == -1)
        return commandError(errno == ENOENT ? REPLY_FILE_NOT_FOUND : REPLY_FAILED);

    struct stat info;
    if (fstat(fd, &info) == -1 || !S_ISREG(info.st_mode) || info.st_size < 0) {
        close(fd);
        return commandError(REPLY_FAILED);
    }

    return (CommandResult_t){
        .reply = { .code = REPLY_OK, .size = (uint64_t)info.st_size },
        .fileFd = fd
    };
}
