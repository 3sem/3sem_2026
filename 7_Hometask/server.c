#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <fcntl.h>
#include <sys/stat.h>

#include "server.h"

int runServer(const char *registrationPath) {
    assert(registrationPath);

    Server server = { .registrationFd = INIT_FD, .clientCount = 0 };
    for (size_t i = 0; i < MAX_CLIENTS; i ++) {
        server.clients[i].rxFd = INIT_FD;
        server.clients[i].txFd = INIT_FD;
    }

    if (mkfifo(registrationPath, PRIVATE_FIFO_MODE) == -1) {
        perror("mkfifo");
        return errMKFIFO;
    }

    server.registrationFd = open(registrationPath, O_RDWR | O_NONBLOCK);
    if (server.registrationFd == -1) {
        perror("open");
        if (unlink(registrationPath) == -1) {
            perror("unlink");
        }
        return errOPEN;
    }

    printf("Server FIFO opened: %s\n", registrationPath);

    errorCode_t result = errSUCCESS;
    if (close(server.registrationFd) == -1) {
        perror("close");
        result = errCLOSE;
    }
    if (unlink(registrationPath) == -1) {
        perror("unlink");
        if (result == errSUCCESS) {
            result = errUNLINK;
        }
    }
    return result;
}
