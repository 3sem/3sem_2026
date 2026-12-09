#ifndef SERVER_H
#define SERVER_H

#include <stddef.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <pthread.h>
#include <signal.h>
#include <sys/select.h>

#include "consts.h"

typedef struct {
    char line[MAX_COMMAND_LENGTH];
    size_t length;
} CommandBuffer;

typedef struct {
    int txFd;
    int rxFd;
    CommandBuffer input;
    pthread_t thread;
    bool threadCreated;
    atomic_bool busy;
    char filename[MAX_COMMAND_LENGTH];
} Client;

typedef struct {
    int registrationFd;
    int signalFd;
    Client clients[MAX_CLIENTS_COUNT];
    size_t clientCount;
} Server;

typedef errorCode_t (*CommandHandler)(void *context, char *line);

errorCode_t handleCommandLines(int fd, CommandBuffer *input,
                                       CommandHandler handler, void *context);

errorCode_t initServer(Server *server, const char *registrationPath);

errorCode_t initServerSignals(Server *server);

errorCode_t cleanServerSignals(Server *server);

errorCode_t serverLoop(Server *server);

int prepareReadSet(const Server *server, fd_set *readSet);

errorCode_t handleGETCommand(void *context, char *line);

errorCode_t cleanServer(Server *server, const char *registrationPath);

errorCode_t registerClient(void *context, char *command);

int runServer(const char *registrationPath);

errorCode_t sendFile(int rxFd, const char *filename);

void *sendFileThread(void *argument);

#endif
