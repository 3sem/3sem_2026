#include "signalUtils.h"

#include <errno.h>
#include <stddef.h>

int blockTransferSignal(sigset_t *signalSet)
{
    if (sigemptyset(signalSet) == -1 ||
        sigaddset(signalSet, SIGRTMIN) == -1)
        return -1;

    return sigprocmask(SIG_BLOCK, signalSet, NULL);
}

int waitTransferSignal(const sigset_t *signalSet, siginfo_t *signalInfo)
{
    int receivedSignal;
    do {
        receivedSignal = sigwaitinfo(signalSet, signalInfo);
    } while (receivedSignal == -1 && errno == EINTR);

    return receivedSignal;
}
