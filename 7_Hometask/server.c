#include <stdio.h>
#include <assert.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <string.h>

#include "server.h"
#include "io.h"

errorCode_t initServer(Server *server, const char *registrationPath) {
    assert(server);
    assert(registrationPath);

    server->registrationFd = INIT_FD;
    server->clientCount = 0;
    for (size_t i = 0; i < MAX_CLIENTS_COUNT; i ++) {
        server->clients[i].rxFd = INIT_FD;
        server->clients[i].txFd = INIT_FD;
    }

    if (mkfifo(registrationPath, PRIVATE_FIFO_MODE) == -1) {
        perror("mkfifo");
        return errMKFIFO;
    }

    server->registrationFd = open(registrationPath, O_RDWR | O_NONBLOCK);
    if (server->registrationFd == -1) {
        perror("open");
        if (unlink(registrationPath) == -1) {
            perror("unlink");
        }
        return errOPEN;
    }

    printf("Server FIFO opened: %s\n", registrationPath);

    return errSUCCESS;
}

errorCode_t waitRegistration(Server *server) {
    assert(server);

    fd_set serverSet;
    FD_ZERO(&serverSet);
    if (server->registrationFd >= FD_SETSIZE) {
        fprintf(stderr, "Registration descriptor is too large for select\n");
        return errSELECT;
    }
    FD_SET(server->registrationFd, &serverSet);

    CommandBuffer input = {0};
    while (1) {
        fd_set readySet = serverSet;
        int readyCount = select(server->registrationFd + 1,
                                &readySet, NULL, NULL, NULL);
        if (readyCount == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            return errSELECT;
        }

        if (FD_ISSET(server->registrationFd, &readySet)) {
            errorCode_t result = handleRegistrations(server, &input);
            if (result != errSUCCESS) {
                return result;
            }

        }
    }

    return errSUCCESS;
}

errorCode_t cleanServer(Server *server, const char *registrationPath) {
    assert(server);
    assert(registrationPath);

    errorCode_t result = errSUCCESS;

    for (size_t i = 0; i < server->clientCount; ++i) {
        if (close(server->clients[i].txFd) == -1) {
            perror("close TX");
            result = errCLOSE;
        }
        if (close(server->clients[i].rxFd) == -1) {
            perror("close RX");
            result = errCLOSE;
        }
        server->clients[i].txFd = INIT_FD;
        server->clients[i].rxFd = INIT_FD;
    }
    server->clientCount = 0;

    if (close(server->registrationFd) == -1) {
        perror("close");
        if (result == errSUCCESS) {
            result = errCLOSE;
        }
    }
    server->registrationFd = INIT_FD;
    if (unlink(registrationPath) == -1) {
        perror("unlink");
        if (result == errSUCCESS) {
            result = errUNLINK;
        }
    }
    return result;
}

int runServer(const char *registrationPath) {
    assert(registrationPath);

    Server server = {0};
    errorCode_t result = initServer(&server, registrationPath);
    if (result != errSUCCESS) {
        return result;
    }

    result = waitRegistration(&server);
    errorCode_t cleanupResult = cleanServer(&server, registrationPath);
    return result == errSUCCESS ? cleanupResult : result;
}

errorCode_t registerClient(Server *server, char *command) {
    assert(server);
    assert(command);

    if (server->clientCount >= MAX_CLIENTS_COUNT) {
        return errCLIENTS_LIMIT;
    }

    char *savePtr = NULL;
    const char *cmdDelim = " \t\r\n";

    char *commandName = strtok_r(command, cmdDelim, &savePtr);
    char *txPath = strtok_r(NULL, cmdDelim, &savePtr);
    char *rxPath = strtok_r(NULL, cmdDelim, &savePtr);
    char *extra = strtok_r(NULL, cmdDelim, &savePtr);

    if (!commandName || strcmp(commandName, "REGISTER") != 0 ||
        !txPath || !rxPath || extra) {
        return errCOMMAND;
    }

    int txFd = open(txPath, O_RDWR | O_NONBLOCK);
    if (txFd == -1) {
        perror("open");
        return errOPEN;
    }

    int rxFd = open(rxPath, O_RDWR | O_NONBLOCK);
    if (rxFd == -1) {
        perror("open");
        close(txFd);
        return errOPEN;
    }

    if (txFd >= FD_SETSIZE) {
        close(rxFd);
        close(txFd);
        return errSELECT;
    }

    if (writeFromBuffer(rxFd, "ACK\n", 4) != errSUCCESS) {
        close(rxFd);
        close(txFd);
        return errWRITE;
    }

    server->clients[server->clientCount].txFd = txFd;
    server->clients[server->clientCount].rxFd = rxFd;
    server->clientCount++;

    return errSUCCESS;
}

errorCode_t handleRegistrations(Server *server, CommandBuffer *input) {
    assert(server);
    assert(input);

    char buffer[MAX_COMMAND_LENGTH];
    ssize_t readBytes = read(server->registrationFd, buffer, sizeof(buffer));
    if (readBytes == -1) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            return errSUCCESS;
        }
        perror("read");
        return errREAD;
    }
    if (readBytes == 0) {
        return errEOF;
    }

    for (ssize_t i = 0; i < readBytes; ++i) {
        if (buffer[i] == '\n') {
            input->line[input->length] = '\0';
            errorCode_t result = registerClient(server, input->line);
            if (result != errSUCCESS) {
                fprintf(stderr, "Registration failed: %d\n", result);
            }
            input->length = 0;
        } else {
            if (input->length == sizeof(input->line) - 1) {
                fprintf(stderr, "Registration command is too long\n");
                return errCOMMAND;
            }
            input->line[input->length++] = buffer[i];
        }
    }
    return errSUCCESS;
}
