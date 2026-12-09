#include "clientTransmit.h"

#include "common/ipc/unixSocket.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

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
