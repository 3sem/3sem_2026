#include "signal.h"

#include <stdio.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>

enum TRANSFER_SIGNAL_PROTOCOL{
    TRANSFER_EOF = 256,
    TRANSFER_ACK = 257,
    TRANSFER_WRITE_ERROR = 258,
};

enum { INITIAL_BUFFER_CAPACITY = 256 };

static int sendValue(pid_t pid, int value);

int sigSend(pid_t receiverPid, const FileBuffer *buffer){
    if (receiverPid <= 0){
        return -1;
    }

    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGRTMIN);
    const struct timespec timeout = { .tv_sec = 5 };

    for(size_t curByte = 0; ; curByte++){
        bool isEof = curByte == buffer->size;
        int value = isEof ? TRANSFER_EOF : (unsigned char)buffer->data[curByte];
        if (sendValue(receiverPid, value) == -1){
            return -1;
        }

        siginfo_t info;
        if (sigtimedwait(&signals, &info, &timeout) == -1) {
            perror("wait for ACK");
            return -1;
        }

        if (info.si_pid != receiverPid || info.si_code != SI_QUEUE) {
            fprintf(stderr, "Unexpected ACK\n");
            return -1;
        }

        int response = info.si_value.sival_int;
        if (isEof && response == TRANSFER_WRITE_ERROR) {
            fprintf(stderr, "Receiver could not write the output file\n");
            return -1;
        }
        if (response != TRANSFER_ACK) {
            fprintf(stderr, "Unexpected ACK\n");
            return -1;
        }
        if (isEof)
            return 0;
    }
}

int sigRead(pid_t senderPid, FileBuffer *buffer){
    if (senderPid <= 0) {
        fprintf(stderr, "Invalid sender PID\n");
        return -1;
    }

    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGRTMIN);

    size_t used = 0;
    const struct timespec timeout = { .tv_sec = 5 };

    while(1){
        siginfo_t info;
        if (sigtimedwait(&signals, &info, &timeout) == -1) {
            perror("wait for file data");
            return -1;
        }

        if (info.si_pid != senderPid || info.si_code != SI_QUEUE) {
            fprintf(stderr, "Unexpected signal\n");
            return -1;
        }

        if (info.si_value.sival_int == TRANSFER_EOF) {
            buffer->size = used;
            return 0;
        }

        int value = info.si_value.sival_int;
        if (value < 0 || value > 255) {
            fprintf(stderr, "Invalid file byte: %d\n", value);
            return -1;
        }

        if (used == buffer->size) {
            if (buffer->size > SIZE_MAX / 2) {
                fprintf(stderr, "File buffer is too large\n");
                return -1;
            }

            size_t newCapacity = buffer->size == 0 ? INITIAL_BUFFER_CAPACITY : buffer->size * 2;
            if (reallocFileBuffer(buffer, newCapacity) == -1)
                return -1;
        }

        ((unsigned char *)buffer->data)[used++] = (unsigned char)value;

        if (sendValue(senderPid, TRANSFER_ACK) == -1){
            return -1;
        }
    }
}

int sigConfirmWrite(pid_t senderPid, int writeResult){
    return sendValue(senderPid, writeResult == 0 ? TRANSFER_ACK : TRANSFER_WRITE_ERROR);
}

int sigPrepare(){
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGRTMIN);
    return sigprocmask(SIG_BLOCK, &signals, NULL);
}

static int sendValue(pid_t pid, int value){
    if (pid <= 0) {
        fprintf(stderr, "Invalid destination PID\n");
        return -1;
    }

    union sigval payload = { .sival_int = value };
    if (sigqueue(pid, SIGRTMIN, payload) == -1) {
        perror("sigqueue");
        return -1;
    }

    return 0;
}
