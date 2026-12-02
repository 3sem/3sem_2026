#include "receiverFuncs.h"
#include "signalUtils.h"
#include "constants.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

static ExitCode writeAll(int outputFd, const unsigned char *data, size_t dataSize)
{
    size_t offset = 0;
    while (offset < dataSize) {
        ssize_t bytesWritten = write(outputFd, data + offset, dataSize - offset);
        if (bytesWritten == -1 && errno == EINTR)
            continue;
        if (bytesWritten <= 0) {
            if (bytesWritten == 0)
                errno = EIO;
            perror("Write output");
            return EXIT_FILE_ERROR;
        }
        offset += (size_t)bytesWritten;
    }
    return EXIT_OK;
}

static ExitCode receiveBlocks(const sigset_t *signalSet, int outputFd, pid_t *senderPidOut)
{
    pid_t senderPid = 0;
    for (;;) {
        siginfo_t signalInfo;
        if (waitTransferSignal(signalSet, &signalInfo) == -1) {
            perror("Wait for SIGRTMIN");
            return EXIT_SIGNAL_ERROR;
        }

        if (signalInfo.si_code != SI_QUEUE || signalInfo.si_pid <= 1 ||
            (senderPid != 0 && signalInfo.si_pid != senderPid)) {
            fprintf(stderr, "Expected a queued signal from a sender\n");
            return EXIT_PROTOCOL_ERROR;
        }

        senderPid = signalInfo.si_pid;
        int dataSize = signalInfo.si_value.sival_int;
        if (dataSize < 0 || dataSize > 4) {
            fprintf(stderr, "Invalid block size\n");
            return EXIT_PROTOCOL_ERROR;
        }
        if (dataSize == 0) {
            *senderPidOut = senderPid;
            return EXIT_OK;
        }

        if (dataSize > 0) {
            if (waitTransferSignal(signalSet, &signalInfo) == -1) {
                perror("Wait for block data");
                return EXIT_SIGNAL_ERROR;
            }
            if (signalInfo.si_code != SI_QUEUE || signalInfo.si_pid != senderPid) {
                fprintf(stderr, "Invalid block sender\n");
                return EXIT_PROTOCOL_ERROR;
            }
        }

        unsigned char data[4];
        memcpy(data, &signalInfo.si_value.sival_int, sizeof(data));
        if (writeAll(outputFd, data, (size_t)dataSize) != EXIT_OK)
            return EXIT_FILE_ERROR;

        union sigval replyValue = {.sival_int = signalInfo.si_value.sival_int};
        if (sigqueue(senderPid, SIGRTMIN, replyValue) == -1) {
            perror("Send ACK");
            return EXIT_SIGNAL_ERROR;
        }

    }
}

ExitCode receiveFile(const sigset_t *signalSet, const char *fileName)
{
    int outputFd = open(fileName, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (outputFd == -1) {
        perror("Open output");
        return EXIT_FILE_ERROR;
    }

    pid_t senderPid = 0;
    ExitCode result = receiveBlocks(signalSet, outputFd, &senderPid);
    if (close(outputFd) == -1) {
        perror("Close output");
        return EXIT_FILE_ERROR;
    }
    if (result != EXIT_OK)
        return result;

    union sigval eofReply = {.sival_int = 0};
    if (sigqueue(senderPid, SIGRTMIN, eofReply) == -1) {
        perror("Send EOF ACK");
        return EXIT_SIGNAL_ERROR;
    }
    return EXIT_OK;
}
