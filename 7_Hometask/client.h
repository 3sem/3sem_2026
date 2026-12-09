#ifndef CLIENT_H
#define CLIENT_H

#include <stdbool.h>

#include "consts.h"

typedef struct {
    char txPath[FIFO_PATH_LENGTH];
    char rxPath[FIFO_PATH_LENGTH];
    int txFd;
    int rxFd;
    bool txCreated;
    bool rxCreated;
} ClientState;

errorCode_t initClient(ClientState *client);

errorCode_t registerOnServer(ClientState *client, const char *registrationPath);

errorCode_t cleanClient(ClientState *client);

errorCode_t downloadFile(ClientState *client, const char *filename, const char *outputPath);

errorCode_t clientLoop(ClientState *client);

errorCode_t handleInputCommand(ClientState *client, char *line, bool *running);

errorCode_t handleDownloadCommand(ClientState *client, const char *filename,
                                  const char *outputPath);

int runClient(const char *registrationPath);

#endif
