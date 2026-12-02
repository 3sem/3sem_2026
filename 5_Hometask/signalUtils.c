#include "signalUtils.h"

#include <stddef.h>

int blockTransferSignal(sigset_t *signalSet)
{
    if (sigemptyset(signalSet) == -1 ||
        sigaddset(signalSet, SIGRTMIN) == -1)
        return -1;

    return sigprocmask(SIG_BLOCK, signalSet, NULL);
}
