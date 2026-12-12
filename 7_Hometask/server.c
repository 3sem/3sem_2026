#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/signalfd.h>
#include <string.h>

#include "server.h"
#include "io.h"

errorCode_t initServer(Server *server, const char *registrationPath) {
    assert(server);
    assert(registrationPath);

    server->registrationFd = INIT_FD;
    server->signalFd = INIT_FD;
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

    errorCode_t result = initServerSignals(server);
    if (result == errSUCCESS) {
        result = initThreadPool(&server->pool);
    }
    if (result != errSUCCESS) {
        cleanServer(server, registrationPath);
        return result;
    }

    printf("Server FIFO opened: %s\n", registrationPath);
    return errSUCCESS;
}

errorCode_t initServerSignals(Server *server) {
    assert(server);

    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);

    int error = pthread_sigmask(SIG_BLOCK, &mask, NULL);
    if (error != 0) {
        fprintf(stderr, "pthread_sigmask: %s\n", strerror(error));
        return errSIGNAL;
    }

    server->signalFd = signalfd(INIT_FD, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (server->signalFd == INIT_FD) {
        perror("signalfd");
        return errSIGNAL;
    }
    return errSUCCESS;
}

int prepareReadSet(const Server *server, fd_set *readSet) {
    assert(server);
    assert(readSet);

    FD_ZERO(readSet);
    FD_SET(server->registrationFd, readSet);
    FD_SET(server->signalFd, readSet);

    int maxFd = server->registrationFd;
    if (server->signalFd > maxFd) {
        maxFd = server->signalFd;
    }
    for (size_t i = 0; i < server->clientCount; ++i) {
        int fd = server->clients[i].txFd;
        FD_SET(fd, readSet);
        if (fd > maxFd) {
            maxFd = fd;
        }
    }

    return maxFd;
}

errorCode_t serverLoop(Server *server) {
    assert(server);

    if (server->registrationFd >= FD_SETSIZE || server->signalFd >= FD_SETSIZE) {
        fprintf(stderr, "Server descriptor is too large for select\n");
        return errSELECT;
    }

    CommandBuffer input = {0};
    while (1) {
        fd_set readySet;
        size_t clientCount = server->clientCount;
        int maxFd = prepareReadSet(server, &readySet);

        int readyCount = select(maxFd + 1, &readySet, NULL, NULL, NULL);
        if (readyCount == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            return errSELECT;
        }

        if (FD_ISSET(server->signalFd, &readySet)) {
            return errSUCCESS;
        }

        if (FD_ISSET(server->registrationFd, &readySet)) {
            errorCode_t result = handleCommandLines(server->registrationFd, &input,
                                                     registerClient, server);
            if (result != errSUCCESS) {
                return result;
            }
        }

        for (size_t i = 0; i < clientCount; ++i) {
            int fd = server->clients[i].txFd;
            if (!FD_ISSET(fd, &readySet)) {
                continue;
            }

            errorCode_t result = handleCommandLines(fd, &server->clients[i].input,
                                                     handleGETCommand, &server->clients[i]);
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
    if (server->pool.workerCount > 0) {
        result = cleanThreadPool(&server->pool);
    }

    for (size_t i = 0; i < server->clientCount; ++i) {
        Client *client = &server->clients[i];
        if (client->threadCreated) {
            int threadError = pthread_join(client->thread, NULL);
            if (threadError != 0) {
                fprintf(stderr, "pthread_join: %s\n", strerror(threadError));
                result = errTHREAD;
            }
            client->threadCreated = false;
        }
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
    errorCode_t signalResult = cleanServerSignals(server);
    return result == errSUCCESS ? signalResult : result;
}

errorCode_t cleanServerSignals(Server *server) {
    assert(server);

    errorCode_t result = errSUCCESS;
    if (server->signalFd != INIT_FD && close(server->signalFd) == -1) {
        perror("close signal FD");
        if (result == errSUCCESS) {
            result = errCLOSE;
        }
    }
    server->signalFd = INIT_FD;
    return result;
}

int runServer(const char *registrationPath) {
    assert(registrationPath);

    Server server = {0};
    errorCode_t result = initServer(&server, registrationPath);
    if (result != errSUCCESS) {
        return result;
    }

    result = serverLoop(&server);
    errorCode_t cleanupResult = cleanServer(&server, registrationPath);
    return result == errSUCCESS ? cleanupResult : result;
}

errorCode_t registerClient(void *context, char *command) {
    Server *server = context;
    assert(server);
    assert(command);

    if (server->clientCount >= MAX_CLIENTS_COUNT) {
        return errCLIENTS_LIMIT;
    }

    char *savePtr = NULL;

    char *commandName = strtok_r(command, COMMAND_DELIMITERS, &savePtr);
    char *txPath = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    char *rxPath = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    char *extra = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);

    if (!commandName || strcmp(commandName, "REGISTER") != 0 ||
        !txPath || !rxPath || extra) {
        return errCOMMAND;
    }

    int txFd = open(txPath, O_RDWR | O_NONBLOCK);
    if (txFd == -1) {
        perror("open");
        return errOPEN;
    }

    int rxFd = open(rxPath, O_RDWR);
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

    printf("Server registered client num %ld\n", server->clientCount);
    server->clients[server->clientCount].txFd = txFd;
    server->clients[server->clientCount].rxFd = rxFd;
    server->clients[server->clientCount].input = (CommandBuffer){0};
    server->clients[server->clientCount].threadCreated = false;
    server->clientCount++;

    return errSUCCESS;
}

errorCode_t handleCommandLines(int fd, CommandBuffer *input,
                                     CommandHandler handler, void *context) {
    assert(input);
    assert(handler);
    assert(context);

    char buffer[MAX_COMMAND_LENGTH];
    ssize_t readBytes = read(fd, buffer, sizeof(buffer));
    if (readBytes == -1) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            return errSUCCESS;
        }
        perror("read command");
        return errREAD;
    }
    if (readBytes == 0) {
        return errEOF;
    }

    for (ssize_t i = 0; i < readBytes; ++i) {
        if (buffer[i] == '\n') {
            input->line[input->length] = '\0';
            errorCode_t result = handler(context, input->line);
            if (result != errSUCCESS) {
                fprintf(stderr, "Command failed: %d\n", result);
            }
            input->length = 0;
        } else {
            if (input->length == sizeof(input->line) - 1) {
                fprintf(stderr, "Command is too long\n");
                return errCOMMAND;
            }
            input->line[input->length++] = buffer[i];
        }
    }
    return errSUCCESS;
}

errorCode_t handleGETCommand(void *context, char *line) {
    Client *client = context;
    assert(client);
    assert(line);

    char *savePtr = NULL;

    char *commandName = strtok_r(line, COMMAND_DELIMITERS, &savePtr);
    char *filename = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    char *extra = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);

    if (!commandName || strcmp(commandName, "GET") != 0 || !filename || extra) {
        return errCOMMAND;
    }

    if (client->threadCreated) {
        int error = pthread_join(client->thread, NULL);
        if (error != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(error));
            return errTHREAD;
        }
        client->threadCreated = false;
    }

    strcpy(client->filename, filename);
    int error = pthread_create(&client->thread, NULL, sendFileThread, client);
    if (error != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(error));
        int64_t failedSize = -1;
        writeFromBuffer(client->rxFd, &failedSize, sizeof(failedSize));
        return errTHREAD;
    }
    client->threadCreated = true;
    return errSUCCESS;
}

errorCode_t sendFile(int rxFd, const char *filename) {
    assert(filename);

    int fileFd = open(filename, O_RDONLY | O_NONBLOCK);
    struct stat info = {0};
    int64_t size = -1;
    if (fileFd == INIT_FD) {
        perror("open file");
    } else if (fstat(fileFd, &info) == -1) {
        perror("fstat");
    } else {
        size = info.st_size;
    }

    errorCode_t result = writeFromBuffer(rxFd, &size, sizeof(size));
    if (result == errSUCCESS) {
        result = size < 0 ? errOPEN : copyBytes(fileFd, rxFd, size);
    }
    if (fileFd != INIT_FD && close(fileFd) == -1 && result == errSUCCESS) {
        result = errCLOSE;
    }
    return result;
}

void *sendFileThread(void *argument) {
    Client *client = argument;
    assert(client);

    printf("Start sending\n");
    errorCode_t result = sendFile(client->rxFd, client->filename);
    if (result != errSUCCESS) {
        fprintf(stderr, "File transfer failed: %d\n", result);
    }
    printf("End sending\n");
    return NULL;
}
