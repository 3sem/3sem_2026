#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "client.h"
#include "io.h"

errorCode_t initClient(ClientState *client) {
    assert(client);

    *client = (ClientState){ .txFd = INIT_FD, .rxFd = INIT_FD };

    int txLength = snprintf(client->txPath, sizeof(client->txPath),
                            "/tmp/client_%ld_tx", (long)getpid());
    int rxLength = snprintf(client->rxPath, sizeof(client->rxPath),
                            "/tmp/client_%ld_rx", (long)getpid());
    if (txLength < 0 || (size_t)txLength >= sizeof(client->txPath) ||
        rxLength < 0 || (size_t)rxLength >= sizeof(client->rxPath)) {
        return errSNPRINTF;
    }

    if (mkfifo(client->txPath, PRIVATE_FIFO_MODE) == -1) {
        perror("mkfifo TX");
        return errMKFIFO;
    }
    client->txCreated = true;
    if (mkfifo(client->rxPath, PRIVATE_FIFO_MODE) == -1) {
        perror("mkfifo RX");
        cleanClient(client);
        return errMKFIFO;
    }
    client->rxCreated = true;

    client->rxFd = open(client->rxPath, O_RDWR);
    if (client->rxFd == -1) {
        perror("open RX");
        cleanClient(client);
        return errOPEN;
    }

    return errSUCCESS;
}

errorCode_t registerOnServer(ClientState *client, const char *registrationPath) {
    assert(client);
    assert(registrationPath);

    char command[MAX_COMMAND_LENGTH];
    int length = snprintf(command, sizeof(command), "REGISTER %s %s\n",
                          client->txPath, client->rxPath);
    if (length < 0 || (size_t)length >= sizeof(command)) {
        return errCOMMAND;
    }

    int registrationFd = open(registrationPath, O_WRONLY | O_NONBLOCK);
    if (registrationFd == -1) {
        perror("open registration FIFO");
        return errOPEN;
    }

    ssize_t written = 0;
    do {
        written = write(registrationFd, command, (size_t)length);
    } while (written == -1 && errno == EINTR);

    errorCode_t result = errSUCCESS;
    if (written != length) {
        if (written == -1) {
            perror("write registration");
        }
        result = errWRITE;
    }
    if (close(registrationFd) == -1) {
        perror("close registration FIFO");
        if (result == errSUCCESS) {
            result = errCLOSE;
        }
    }
    if (result != errSUCCESS) {
        return result;
    }

    char response[4];
    result = readInBuffer(client->rxFd, response, sizeof(response));
    if (result != errSUCCESS) {
        return result;
    }
    if (memcmp(response, "ACK\n", sizeof(response)) != 0) {
        return errCOMMAND;
    }

    client->txFd = open(client->txPath, O_WRONLY);
    if (client->txFd == -1) {
        perror("open TX");
        return errOPEN;
    }
    return errSUCCESS;
}

errorCode_t cleanClient(ClientState *client) {
    assert(client);

    errorCode_t result = errSUCCESS;
    if (client->txFd != INIT_FD && close(client->txFd) == -1) {
        perror("close TX");
        result = errCLOSE;
    }
    client->txFd = INIT_FD;
    if (client->rxFd != INIT_FD && close(client->rxFd) == -1) {
        perror("close RX");
        result = errCLOSE;
    }
    client->rxFd = INIT_FD;

    if (client->txCreated) {
        if (unlink(client->txPath) == -1) {
            perror("unlink TX");
            if (result == errSUCCESS) {
                result = errUNLINK;
            }
        } else {
            client->txCreated = false;
        }
    }
    if (client->rxCreated) {
        if (unlink(client->rxPath) == -1) {
            perror("unlink RX");
            if (result == errSUCCESS) {
                result = errUNLINK;
            }
        } else {
            client->rxCreated = false;
        }
    }
    return result;
}

int runClient(const char *registrationPath) {
    assert(registrationPath);

    ClientState client = {0};
    errorCode_t result = initClient(&client);
    if (result != errSUCCESS) {
        return result;
    }

    result = registerOnServer(&client, registrationPath);
    if (result == errSUCCESS) {
        result = clientLoop(&client);
        if (result == errSUCCESS) {
            result = writeFromBuffer(client.txFd, "QUIT\n", 5);
        }
    }
    errorCode_t cleanupResult = cleanClient(&client);
    return result == errSUCCESS ? cleanupResult : result;
}

errorCode_t clientLoop(ClientState *client) {
    assert(client);

    bool running = true;
    char line[MAX_COMMAND_LENGTH];
    while (running && fgets(line, sizeof(line), stdin)) {
        errorCode_t result = handleInputCommand(client, line, &running);
        if (result != errSUCCESS) {
            return result;
        }
    }
    return ferror(stdin) ? errREAD : errSUCCESS;
}

errorCode_t handleInputCommand(ClientState *client, char *line, bool *running) {
    assert(client);
    assert(line);
    assert(running);

    char *savePtr = NULL;
    char *command = strtok_r(line, COMMAND_DELIMITERS, &savePtr);
    char *filename = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    char *outputPath = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    char *extra = strtok_r(NULL, COMMAND_DELIMITERS, &savePtr);
    if (!command) {
        return errSUCCESS;
    }
    if (strcmp(command, "quit") == 0 && !filename) {
        *running = false;
        return errSUCCESS;
    }
    if (strcmp(command, "GET") != 0 || !filename || !outputPath || extra) {
        puts("Commands: GET <filename> <output> | quit");
        return errSUCCESS;
    }
    return handleDownloadCommand(client, filename, outputPath);
}

errorCode_t handleDownloadCommand(ClientState *client, const char *filename,
                                  const char *outputPath) {
    errorCode_t result = downloadFile(client, filename, outputPath);
    if (result == errSUCCESS) {
        printf("Saved file to %s\n", outputPath);
    } else if (result == errOPEN || result == errSNPRINTF) {
        fprintf(stderr, "Download failed: %d\n", result);
        return errSUCCESS;
    }
    return result;
}

errorCode_t downloadFile(ClientState *client, const char *filename, const char *outputPath) {
    assert(client);
    assert(filename);
    assert(outputPath);

    char command[MAX_COMMAND_LENGTH];
    int length = snprintf(command, sizeof(command), "GET %s\n", filename);
    if (length < 0 || (size_t)length >= sizeof(command)) {
        return errSNPRINTF;
    }
    int outputFd = open(outputPath, O_WRONLY | O_CREAT | O_EXCL, PRIVATE_FIFO_MODE);
    if (outputFd == -1) {
        perror("open output");
        return errOPEN;
    }

    errorCode_t result = writeFromBuffer(client->txFd, command, (size_t)length);
    int64_t size = 0;
    if (result == errSUCCESS) {
        result = readInBuffer(client->rxFd, &size, sizeof(size));
    }
    if (result == errSUCCESS) {
        result = size < 0 ? errOPEN : copyBytes(client->rxFd, outputFd, size);
    }

    if (close(outputFd) == -1) {
        perror("close output");
        if (result == errSUCCESS) {
            result = errCLOSE;
        }
    }
    if (result != errSUCCESS && unlink(outputPath) == -1) {
        perror("unlink incomplete output");
    }
    return result;
}
