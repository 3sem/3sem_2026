#include "senderFuncs.h"
#include "signalUtils.h"

#include <assert.h>
#include <stdio.h>

int main(int argc, char **argv) {
    assert(argv);

    if (argc != SENDER_ARG_COUNT) {
        fprintf(stderr, "Usage: %s RECEIVER_PID INPUT\n", argv[PROGRAM_NAME_ARG]);
        return errINVALID_ARG;
    }

    pid_t receiverPid = UNSET_PID;
    errorCode_t result = parseReceiverPid(argv[RECEIVER_PID_ARG], &receiverPid);
    if (result != errSUCCESS) {
        fprintf(stderr, "Invalid receiver PID\n");
        return result;
    }

    sigset_t signalSet = {0};
    result = blockTransferSignal(&signalSet);
    if (result != errSUCCESS) {
        perror("Block SIGRTMIN");
        return result;
    }

    return sendFile(argv[INPUT_FILE_ARG], receiverPid, &signalSet);
}
