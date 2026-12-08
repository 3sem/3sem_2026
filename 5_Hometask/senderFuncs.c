#include "senderFuncs.h"
#include "signalUtils.h"
#include "constants.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static errorCode_t readPidMax(long *pidMax) {
    assert(pidMax);

    FILE *pidMaxFile = fopen("/proc/sys/kernel/pid_max", "r");
    if (!pidMaxFile) {
        return errREAD_PID_MAX;
    }

    long limit = 0;
    int fieldsRead = fscanf(pidMaxFile, "%ld", &limit);
    if (fclose(pidMaxFile) == EOF || fieldsRead != 1 || limit <= MIN_PID) {
        return errREAD_PID_MAX;
    }

    *pidMax = limit;
    return errSUCCESS;
}

errorCode_t parseReceiverPid(const char *text, pid_t *receiverPid) {
    assert(text);
    assert(receiverPid);

    char *end = NULL;
    errno = 0;
    long parsedPid = strtol(text, &end, PID_DECIMAL_BASE);
    if (errno != 0 || end == text || *end != '\0' ||
        parsedPid < MIN_PID || parsedPid == getpid()) {
        return errINVALID_PID;
    }

    long pidMax = 0;
    errorCode_t result = readPidMax(&pidMax);
    if (result != errSUCCESS) {
        return result;
    }
    if (parsedPid >= pidMax) {
        return errINVALID_PID;
    }

    *receiverPid = (pid_t)parsedPid;
    return errSUCCESS;
}

static errorCode_t readNextWord(int inputFd, int *word, size_t *dataSize) {
    assert(word);
    assert(dataSize);

    *word = 0;
    ssize_t bytesRead = -1;
    do {
        bytesRead = read(inputFd, word, sizeof(*word));
    } while (bytesRead == -1 && errno == EINTR);

    if (bytesRead == -1) {
        perror("Read input");
        return errREAD_INPUT;
    }
    *dataSize = (size_t)bytesRead;
    return errSUCCESS;
}

static errorCode_t waitForAck(const sigset_t *signalSet, pid_t receiverPid, int expectedWord) {
    assert(signalSet);

    siginfo_t replyInfo = {0};
    errorCode_t result = waitTransferSignal(signalSet, &replyInfo);
    if (result != errSUCCESS) {
        perror("Wait for ACK");
        return result;
    }
    if (replyInfo.si_code != SI_QUEUE || replyInfo.si_pid != receiverPid ||
        replyInfo.si_value.sival_int != expectedWord) {
        fprintf(stderr, "Invalid ACK\n");
        return errINVALID_ACK;
    }

    return errSUCCESS;
}

static errorCode_t sendBlock(pid_t receiverPid, const sigset_t *signalSet,
                          int word, size_t dataSize) {
    assert(signalSet);

    errorCode_t result = sendTransferSignal(receiverPid, (int)dataSize);
    if (result != errSUCCESS) {
        perror("Send block size");
        return result == errSIGNAL_SEND ? errSEND_SIZE : result;
    }
    if (dataSize != EOF_BLOCK_SIZE) {
        result = sendTransferSignal(receiverPid, word);
        if (result != errSUCCESS) {
            perror("Send block data");
            return result == errSIGNAL_SEND ? errSEND_DATA : result;
        }
    }

    return waitForAck(signalSet, receiverPid, word);
}

static errorCode_t sendBlocks(int inputFd, pid_t receiverPid, const sigset_t *signalSet) {
    assert(signalSet);

    for (;;) {
        int word = 0;
        size_t dataSize = 0;
        errorCode_t result = readNextWord(inputFd, &word, &dataSize);
        if (result != errSUCCESS) {
            return result;
        }

        result = sendBlock(receiverPid, signalSet, word, dataSize);
        if (result != errSUCCESS || dataSize == EOF_BLOCK_SIZE) {
            return result;
        }
    }
}

errorCode_t sendFile(const char *fileName, pid_t receiverPid, const sigset_t *signalSet) {
    assert(fileName);
    assert(signalSet);

    int inputFd = open(fileName, O_RDONLY);
    if (inputFd == -1) {
        perror("Open input");
        return errOPEN_INPUT;
    }

    errorCode_t result = sendBlocks(inputFd, receiverPid, signalSet);

    if (close(inputFd) == -1) {
        perror("Close input");
        return errCLOSE_INPUT;
    }
    if (result == errSUCCESS) {
        puts("Receiver confirmed EOF");
    }
    return result;
}
