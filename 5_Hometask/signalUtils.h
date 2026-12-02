#ifndef SIGNAL_UTILS_H
#define SIGNAL_UTILS_H

#include <signal.h>

int blockTransferSignal(sigset_t *signalSet);

#endif
