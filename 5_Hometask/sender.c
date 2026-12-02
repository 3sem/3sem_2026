#include "senderFuncs.h"
#include "signalUtils.h"

#include <assert.h>
#include <stdio.h>

int main(int argc, char **argv) {
    assert(argv);

    if (argc != 3) {
        fprintf(stderr, "Usage: %s RECEIVER_PID INPUT\n", argv[0]);
        return errINVALID_ARG;
    }

    pid_t receiverPid = 0;
    if (parseReceiverPid(argv[1], &receiverPid) != errSUCCESS) {
        fprintf(stderr, "Invalid receiver PID\n");
        return errINVALID_PID;
    }

    sigset_t signalSet = {0};
    errorCode_t result = blockTransferSignal(&signalSet);
    if (result != errSUCCESS) {
        perror("Block SIGRTMIN");
        return result;
    }

    return sendFile(argv[2], receiverPid, signalSet);
}
