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
    for (size_t i = 0; i < MAX_CLIENTS_COUNT; ++i) {
        if (server->clients[i].txFd == INIT_FD || server->clients[i].closing) {
            continue;
        }
        int fd = server->clients[i].txFd;
        FD_SET(fd, readSet);
        if (fd > maxFd) {
            maxFd = fd;
        }
    }

    return maxFd;
}

errorCode_t closeClientConnection(Client *client) {
    assert(client);

    errorCode_t result = errSUCCESS;
    if (close(client->txFd) == -1) {
        perror("close TX");
        result = errCLOSE;
    }
    if (close(client->rxFd) == -1) {
        perror("close RX");
        result = errCLOSE;
    }

    client->txFd = INIT_FD;
    client->rxFd = INIT_FD;

    return result;
}

errorCode_t cleanClosedClients(Server *server) {
    assert(server);

    int error = pthread_mutex_lock(&server->pool.mutex);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_lock: %s\n", strerror(error));
        return errTHREAD;
    }

    errorCode_t result = errSUCCESS;
    for (size_t i = 0; i < MAX_CLIENTS_COUNT; ++i) {
        Client *client = &server->clients[i];
        if (client->txFd == INIT_FD || !client->closing || client->pendingTaskCount != 0) {
            continue;
        }
        errorCode_t closeResult = closeClientConnection(client);
        if (result == errSUCCESS) {
            result = closeResult;
        }
        --server->clientCount;
    }

    error = pthread_mutex_unlock(&server->pool.mutex);
    if (error != 0) {
        fprintf(stderr, "pthread_mutex_unlock: %s\n", strerror(error));
        return errTHREAD;
    }

    return result;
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

        for (size_t i = 0; i < MAX_CLIENTS_COUNT; ++i) {
            int fd = server->clients[i].txFd;
            if (fd == INIT_FD || server->clients[i].closing || !FD_ISSET(fd, &readySet)) {
                continue;
            }

            errorCode_t result = handleCommandLines(fd, &server->clients[i].input,
                                                    handleClientCommand, server, &server->clients[i]);
            if (result != errSUCCESS) {
                return result;
            }
        }
        errorCode_t result = cleanClosedClients(server);
        if (result != errSUCCESS) {
            return result;
        }

        if (FD_ISSET(server->registrationFd, &readySet)) {
            result = handleCommandLines(server->registrationFd, &input,
                                        registerClient, server, NULL);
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

    for (size_t i = 0; i < MAX_CLIENTS_COUNT; ++i) {
        if (server->clients[i].txFd == INIT_FD) {
            continue;
        }
        errorCode_t closeResult = closeClientConnection(&server->clients[i]);
        if (result == errSUCCESS) {
            result = closeResult;
        }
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

Client *getFreeClientSlot(Server *server) {
    assert(server);

    for (size_t i = 0; i < MAX_CLIENTS_COUNT; ++i) {
        if (server->clients[i].txFd == INIT_FD) {
            return &server->clients[i];
        }
    }
    return NULL;
}

errorCode_t registerClient(Server *server, Client *client, char *command) {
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

    client = getFreeClientSlot(server);
    if (!client) {
        return errCLIENTS_LIMIT;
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

    printf("Server registered client num %zu\n", server->clientCount);
    client->txFd = txFd;
    client->rxFd = rxFd;
    client->input = (CommandBuffer){0};
    client->pendingTaskCount = 0;
    client->closing = false;
    server->clientCount++;

    return errSUCCESS;
}

errorCode_t handleCommandLines(int fd, CommandBuffer *input,
                               CommandHandler handler, Server *server, Client *client) {
    assert(input);
    assert(handler);
    assert(server);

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
            errorCode_t result = handler(server, client, input->line);
            if (result != errSUCCESS) {
                fprintf(stderr, "Command failed: %d\n", result);
            }
            input->length = 0;
            if (client && client->closing) {
                return errSUCCESS;
            }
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

errorCode_t handleClientCommand(Server *server, Client *client, char *line) {
    assert(server);
    assert(client);
    assert(line);

    char *savePtr = NULL;

    char *commandName = strtok_r(line, COMMAND_DELIMITERS, &savePtr);
    char *filename = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    char *extra = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);

    if (commandName && strcmp(commandName, "QUIT") == 0 && !filename) {
        client->closing = true;
        return errSUCCESS;
    }

    if (!commandName || strcmp(commandName, "GET") != 0 || !filename || extra) {
        return errCOMMAND;
    }

    FileTask task = { .client = client };
    strcpy(task.filename, filename);
    return addPoolTask(&server->pool, &task);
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

