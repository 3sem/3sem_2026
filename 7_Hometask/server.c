#include <stdio.h>
#include <assert.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/stat.h>

#include "server.h"

errorCode_t initServer(Server *server, const char *registrationPath) {
    assert(server);
    assert(registrationPath);

    server->registrationFd = INIT_FD;
    server->clientCount = 0;
    for (size_t i = 0; i < MAX_CLIENTS; i ++) {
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

errorCode_t waitRegistration(const Server *server) {
    assert(server);

    fd_set serverSet;
    FD_ZERO(&serverSet);
    if (server->registrationFd >= FD_SETSIZE) {
        fprintf(stderr, "Registration descriptor is too large for select\n");
        return errSELECT;
    }
    FD_SET(server->registrationFd, &serverSet);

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
            char buffer[MAX_COMMAND_LENGTH] = {0};
            ssize_t readBytes = read(server->registrationFd, buffer, sizeof(buffer) - 1);
            if (readBytes == -1) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }
                perror("read");
                return errREAD;
            }
            if (readBytes == 0) {
                fprintf(stderr, "Unexpected EOF on registration FIFO\n");
                return errEOF;
            }

            printf("Received: %s", buffer);
            return errSUCCESS;
        }
    }

    return errSUCCESS;
}

errorCode_t cleanServer(Server *server, const char *registrationPath) {
    assert(server);
    assert(registrationPath);

    errorCode_t result = errSUCCESS;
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
