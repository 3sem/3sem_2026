#include "senderFuncs.h"

#include <stdio.h>

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s RECEIVER_PID INPUT\n", argv[0]);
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

    return sendFile(argv[2], receiverPid, signalSet);
}
