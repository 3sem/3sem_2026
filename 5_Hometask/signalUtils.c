#include "signalUtils.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>

errorCode_t blockTransferSignal(sigset_t *signalSet) {
    assert(signalSet);

    if (sigemptyset(signalSet) == -1)
        return errSIGNAL_SET_INIT;
    if (sigaddset(signalSet, SIGRTMIN) == -1)
        return errSIGNAL_SET_ADD;
    if (sigprocmask(SIG_BLOCK, signalSet, NULL) == -1)
        return errSIGNAL_BLOCK;

    return errSUCCESS;
}

errorCode_t waitTransferSignal(const sigset_t *signalSet, siginfo_t *signalInfo) {
    assert(signalSet);
    assert(signalInfo);

    int receivedSignal = -1;
    do {
        receivedSignal = sigwaitinfo(signalSet, signalInfo);
    } while (receivedSignal == -1 && errno == EINTR);

    return receivedSignal == -1 ? errSIGNAL_WAIT : errSUCCESS;
}
