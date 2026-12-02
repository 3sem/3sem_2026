#include "signalUtils.h"
#include "constants.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>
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

    pid_t senderPid = 0;
    for (;;) {
        siginfo_t signalInfo;
        if (waitTransferSignal(&signalSet, &signalInfo) == -1) {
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

        if (dataSize > 0) {
            if (waitTransferSignal(&signalSet, &signalInfo) == -1) {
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
        printf("Received bytes:");
        for (int byteIndex = 0; byteIndex < dataSize; ++byteIndex)
            printf(" %02x", (unsigned int)data[byteIndex]);
        putchar('\n');

        union sigval replyValue = {.sival_int = signalInfo.si_value.sival_int};
        if (sigqueue(senderPid, SIGRTMIN, replyValue) == -1) {
            perror("Send ACK");
            return EXIT_SIGNAL_ERROR;
        }

        if (dataSize == 0)
            break;
    }

    return EXIT_OK;
}
