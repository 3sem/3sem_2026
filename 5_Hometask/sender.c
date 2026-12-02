#include "signalUtils.h"
#include "constants.h"

#include <errno.h>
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

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s RECEIVER_PID\n", argv[0]);
        return EXIT_INVALID_ARGUMENTS;
    }

    pid_t receiverPid;
    if (parseReceiverPid(argv[1], &receiverPid) != EXIT_OK) {
        fprintf(stderr, "Invalid receiver PID\n");
        return EXIT_INVALID_PID;
    }

    sigset_t signalSet;
    if (blockTransferSignal(&signalSet) == -1) {
        perror("Block SIGRTMIN");
        return EXIT_SIGNAL_ERROR;
    }

    union sigval signalValue = {.sival_int = 42};
    if (sigqueue((pid_t)receiverPid, SIGRTMIN, signalValue) == -1) {
        perror("Send SIGRTMIN");
        return EXIT_SIGNAL_ERROR;
    }

    siginfo_t replyInfo;
    int receivedSignal;
    do {
        receivedSignal = sigwaitinfo(&signalSet, &replyInfo);
    } while (receivedSignal == -1 && errno == EINTR);

    if (receivedSignal == -1) {
        perror("Wait for ACK");
        return EXIT_SIGNAL_ERROR;
    }
    if (replyInfo.si_code != SI_QUEUE || replyInfo.si_pid != receiverPid ||
        replyInfo.si_value.sival_int != 42) {
        fprintf(stderr, "Invalid ACK\n");
        return EXIT_PROTOCOL_ERROR;
    }

    puts("Receiver confirmed 42");
    return EXIT_OK;
}
