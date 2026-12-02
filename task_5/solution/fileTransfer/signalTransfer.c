#define _GNU_SOURCE

#include "transfer.h"

#include "common/fileBuffer.h"
#include "common/ipc/signal.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static pid_t getPeerPid(int fd);

int sendFile(const char* inputFileName, size_t chunkSize){
    assert(inputFileName);
    (void)chunkSize;

    int sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock_fd == -1) {
        perror("socket");
        return -1;
    }

    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    memcpy(addr.sun_path + 1, SIGNAL_SOCKET_PATH, sizeof(SIGNAL_SOCKET_PATH) - 1);
    socklen_t addr_len = offsetof(struct sockaddr_un, sun_path) + sizeof(SIGNAL_SOCKET_PATH);

    if (sigPrepare() == -1) {
        perror("sigPrepare");
        close(sock_fd);
        return -1;
    }
    if (connect(sock_fd, (const struct sockaddr *)&addr,  addr_len) == -1) {
        perror("connect");
        close(sock_fd);
        return -1;
    }

    puts("Connected to receiver");


    FileBuffer buffer = {0};
    if (readFileBuffer(inputFileName, &buffer) == -1) {
        close(sock_fd);
        return -1;
    }

    pid_t receiverPid = getPeerPid(sock_fd);
    int result = sigSend(receiverPid, &buffer);

    freeFileBuffer(&buffer);

    close(sock_fd);

    if (result == 0)
        printf("file successfully sent\n");
    return result;
}

int receiveFile(const char* outputFileName, size_t chunkSize)
{
    (void)chunkSize;

    int sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if(sock_fd == -1){
        perror("socket");
        return -1;
    }

    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    memcpy(addr.sun_path + 1, SIGNAL_SOCKET_PATH, sizeof(SIGNAL_SOCKET_PATH) - 1);
    socklen_t addr_len = offsetof(struct sockaddr_un, sun_path) + sizeof(SIGNAL_SOCKET_PATH);

    if (bind(sock_fd, (const struct sockaddr *)&addr, addr_len) == -1) {
        perror("bind");
        close(sock_fd);
        return -1;
    }

    if (sigPrepare() == -1) {
        perror("sigPrepare");
        close(sock_fd);
        return -1;
    }
    if (listen(sock_fd, 1) == -1) {
        perror("listen");
        close(sock_fd);
        return -1;
    }

    printf("Waiting for sender!\n");
    fflush(stdout);


    int conn_fd = accept(sock_fd, NULL, NULL);
    if (conn_fd == -1) {
        perror("accept");
        close(sock_fd);
        return -1;
    }
    printf("sender connected !\n");


    FileBuffer buffer = {0};

    int senderPid = getPeerPid(conn_fd);
    int result = sigRead(senderPid, &buffer);
    if(result == 0){
        result = writeFileBuffer(outputFileName, &buffer);
        if (sigConfirmWrite(senderPid, result) == -1)
            result = -1;
    }

    freeFileBuffer(&buffer);

    close(conn_fd);
    close(sock_fd);
    return result;
}

static pid_t getPeerPid(int fd)
{
    struct ucred peer = {0};
    socklen_t len = sizeof(peer);

    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) == -1) {
        perror("getsockopt SO_PEERCRED");
        return -1;
    }

    if (len != sizeof(peer) || peer.pid <= 0) {
        fprintf(stderr, "Invalid peer PID\n");
        return -1;
    }

    return peer.pid;
}
