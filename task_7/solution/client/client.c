#include "client.h"

#include "frontend/clientInput.h"
#include "backend/clientTransmit.h"

#include "common/ipc/unixSocket.h"

#include "settings.h"
#include "requestProtocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int runClient(void)
{
    int socketFd = connectUnixStream(SOCKET_CONNECTION_PATH);
    if (socketFd == -1)
        return EXIT_FAILURE;

    int result = EXIT_FAILURE;
    char line[MAX_COMMAND_LENGTH + 1];
    while(1) {
        ServerRequest request = getUserCommand(line, sizeof(line));
        if (ferror(stdin)) {
            perror("stdin");
            goto cleanup;
        }
        if (request.command == COM_INVALID) {
            if (feof(stdin))
                break;
            continue;
        }
        if (sendCommand(socketFd, request) == -1) {
            perror("send");
            goto cleanup;
        }
    }

    result = EXIT_SUCCESS;

cleanup:
    close(socketFd);
    return result;
}
