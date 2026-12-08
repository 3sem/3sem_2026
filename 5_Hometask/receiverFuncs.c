#include "receiverFuncs.h"
#include "signalUtils.h"
#include "constants.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

static errorCode_t writeAll(int outputFd, const unsigned char *data, size_t dataSize) {
    assert(data);

    size_t offset = 0;
    while (offset < dataSize) {
        ssize_t bytesWritten = write(outputFd, data + offset, dataSize - offset);
        if (bytesWritten == -1 && errno == EINTR) {
            continue;
        }
        if (bytesWritten <= 0) {
            if (bytesWritten == 0) {
                errno = EIO;
            }
            perror("Write output");
            return errWRITE_OUTPUT;
        }
        offset += (size_t)bytesWritten;
    }
    return errSUCCESS;
}

static errorCode_t receiveWord(const sigset_t *signalSet, pid_t *senderPid, int *word) {
    assert(signalSet);
    assert(senderPid);
    assert(word);

    siginfo_t signalInfo = {0};
    errorCode_t result = waitTransferSignal(signalSet, &signalInfo);
    if (result != errSUCCESS) {
        perror("Wait for SIGRTMIN");
        return result;
    }
    if (signalInfo.si_code != SI_QUEUE || signalInfo.si_pid < MIN_PID ||
        (*senderPid != UNSET_PID && signalInfo.si_pid != *senderPid)) {
        fprintf(stderr, "Invalid signal sender\n");
        return errINVALID_SENDER;
    }

    *senderPid = signalInfo.si_pid;
    *word = signalInfo.si_value.sival_int;
    return errSUCCESS;
}

static errorCode_t sendAck(pid_t senderPid, int word) {
    errorCode_t result = sendTransferSignal(senderPid, word);
    if (result != errSUCCESS) {
        perror("Send ACK");
        return result == errSIGNAL_SEND ? errSEND_ACK : result;
    }
    return errSUCCESS;
}

static errorCode_t receiveBlock(const sigset_t *signalSet, pid_t *senderPid,
                             int outputFd, int *dataSize) {
    assert(signalSet);
    assert(senderPid);
    assert(dataSize);

    errorCode_t result = receiveWord(signalSet, senderPid, dataSize);
    if (result != errSUCCESS) {
        return result;
    }
    if (*dataSize < EOF_BLOCK_SIZE || *dataSize > SIGNAL_WORD_BYTES) {
        fprintf(stderr, "Invalid block size\n");
        return errINVALID_BLOCK_SIZE;
    }
    if (*dataSize == EOF_BLOCK_SIZE) {
        return errSUCCESS;
    }

    int word = 0;
    result = receiveWord(signalSet, senderPid, &word);
    if (result != errSUCCESS) {
        return result;
    }

    unsigned char data[sizeof(word)] = {0};
    memcpy(data, &word, sizeof(data));
    result = writeAll(outputFd, data, (size_t)*dataSize);
    if (result != errSUCCESS) {
        return result;
    }

    return sendAck(*senderPid, word);
}

static errorCode_t receiveBlocks(const sigset_t *signalSet, int outputFd, pid_t *senderPid) {
    assert(signalSet);
    assert(senderPid);

    for (;;) {
        int dataSize = 0;
        errorCode_t result = receiveBlock(signalSet, senderPid, outputFd, &dataSize);
        if (result != errSUCCESS || dataSize == EOF_BLOCK_SIZE) {
            return result;
        }
    }
}

errorCode_t receiveFile(const sigset_t *signalSet, const char *fileName) {
    assert(signalSet);
    assert(fileName);

    int outputFd = open(fileName, O_WRONLY | O_CREAT | O_EXCL, OUTPUT_FILE_MODE);
    if (outputFd == -1) {
        perror("Open output");
        return errOPEN_OUTPUT;
    }

    pid_t senderPid = UNSET_PID;
    errorCode_t result = receiveBlocks(signalSet, outputFd, &senderPid);
    if (close(outputFd) == -1) {
        perror("Close output");
        return errCLOSE_OUTPUT;
    }
    if (result != errSUCCESS) {
        return result;
    }

    return sendAck(senderPid, EOF_ACK);
}
