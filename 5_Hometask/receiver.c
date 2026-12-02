#include "receiverFuncs.h"
#include "signalUtils.h"

#include <stdio.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s OUTPUT\n", argv[0]);
        return EXIT_INVALID_ARGUMENTS;
    }

    sigset_t signalSet;
    if (blockTransferSignal(&signalSet) == -1) {
        perror("Block SIGRTMIN");
        return EXIT_SIGNAL_ERROR;
    }

    pid_t receiverPid = getpid();
    printf("Receiver PID: %ld\n", (long)receiverPid);

    return receiveFile(&signalSet, argv[1]);
}
