#include "signalUtils.h"
#include "constants.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/types.h>
#include <unistd.h>

int main(void)
{
    sigset_t signalSet;
    if (blockTransferSignal(&signalSet) == -1) {
        perror("Block SIGRTMIN");
        return EXIT_SIGNAL_ERROR;
    }

    pid_t receiverPid = getpid();
    printf("Receiver PID: %ld\n", (long)receiverPid);
    fflush(stdout);

    siginfo_t signalInfo;
    int receivedSignal;
    do {
        receivedSignal = sigwaitinfo(&signalSet, &signalInfo);
    } while (receivedSignal == -1 && errno == EINTR);

    if (receivedSignal == -1) {
        perror("Wait for SIGRTMIN");
        return EXIT_SIGNAL_ERROR;
    }

    if (signalInfo.si_code != SI_QUEUE || signalInfo.si_pid <= 1) {
        fprintf(stderr, "Expected a queued signal from a sender\n");
        return EXIT_PROTOCOL_ERROR;
    }

    printf("Received signal from PID: %ld\n", (long)signalInfo.si_pid);
    printf("Received value: %d\n", signalInfo.si_value.sival_int);

    union sigval replyValue = {.sival_int = signalInfo.si_value.sival_int};
    if (sigqueue(signalInfo.si_pid, SIGRTMIN, replyValue) == -1) {
        perror("Send ACK");
        return EXIT_SIGNAL_ERROR;
    }

    return EXIT_OK;
}
