#include "senderFuncs.h"
#include "signalUtils.h"
#include "constants.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static ExitCode parseReceiverPid(const char *text, pid_t *receiverPid)
{
    char *end;
    errno = 0;
    long parsedPid = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        parsedPid <= 1 || parsedPid > INT_MAX || parsedPid == getpid())
        return EXIT_INVALID_PID;

    *receiverPid = (pid_t)parsedPid;
    return EXIT_OK;
}

static ExitCode readNextWord(int inputFd, int *word, size_t *dataSize)
{
    *word = 0;
    ssize_t bytesRead;
    do {
        bytesRead = read(inputFd, word, sizeof(*word));
    } while (bytesRead == -1 && errno == EINTR);

    if (bytesRead == -1) {
        perror("Read input");
        return EXIT_FILE_ERROR;
    }
    *dataSize = (size_t)bytesRead;
    return EXIT_OK;
}

ExitCode sendFile(const char *fileName, pid_t receiverPid, sigset_t signalSet) {
    int inputFd = open(fileName, O_RDONLY);
    if (inputFd == -1) {
        perror("Open input");
        return EXIT_FILE_ERROR;
    }

    ExitCode result = EXIT_OK;
    for (;;) {
        union sigval signalValue = {0};
        size_t dataSize = 0;
        if (readNextWord(inputFd, &signalValue.sival_int, &dataSize) != EXIT_OK) {
            result = EXIT_FILE_ERROR;
            break;
        }

        union sigval sizeValue = {.sival_int = (int)dataSize};
        if (sigqueue(receiverPid, SIGRTMIN, sizeValue) == -1) {
            perror("Send block size");
            result = EXIT_SIGNAL_ERROR;
            break;
        }
        if (dataSize > 0 && sigqueue(receiverPid, SIGRTMIN, signalValue) == -1) {
            perror("Send block data");
            result = EXIT_SIGNAL_ERROR;
            break;
        }

        siginfo_t replyInfo;
        if (waitTransferSignal(&signalSet, &replyInfo) == -1) {
            perror("Wait for ACK");
            result = EXIT_SIGNAL_ERROR;
            break;
        }
        if (replyInfo.si_code != SI_QUEUE || replyInfo.si_pid != receiverPid ||
            replyInfo.si_value.sival_int != signalValue.sival_int) {
            fprintf(stderr, "Invalid ACK\n");
            result = EXIT_PROTOCOL_ERROR;
            break;
        }

        if (dataSize == 0)
            break;
    }

    if (close(inputFd) == -1) {
        perror("Close input");
        return EXIT_FILE_ERROR;
    }
    if (result == EXIT_OK)
        puts("Receiver confirmed EOF");
    return result;
}
