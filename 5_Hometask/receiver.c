#include "receiverFuncs.h"
#include "signalUtils.h"

#include <assert.h>
#include <stdio.h>
#include <unistd.h>

int main(int argc, char **argv) {
    assert(argv);

    if (argc != RECEIVER_ARG_COUNT) {
        fprintf(stderr, "Usage: %s OUTPUT\n", argv[PROGRAM_NAME_ARG]);
        return errINVALID_ARG;
    }

    sigset_t signalSet = {0};
    errorCode_t result = blockTransferSignal(&signalSet);
    if (result != errSUCCESS) {
        perror("Block SIGRTMIN");
        return result;
    }

    pid_t receiverPid = getpid();
    printf("Receiver PID: %ld\n", (long)receiverPid);

    return receiveFile(&signalSet, argv[OUTPUT_FILE_ARG]);
}
