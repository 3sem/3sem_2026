#ifndef SIGNAL_UTILS_H
#define SIGNAL_UTILS_H

#include <signal.h>

_Static_assert(sizeof(int) == 4, "Protocol requires a 4-byte int");

int blockTransferSignal(sigset_t *signalSet);
int waitTransferSignal(const sigset_t *signalSet, siginfo_t *signalInfo);

#endif
