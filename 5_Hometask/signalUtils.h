#ifndef SIGNAL_UTILS_H
#define SIGNAL_UTILS_H

#include "constants.h"

#include <signal.h>

errorCode_t blockTransferSignal(sigset_t *signalSet);

errorCode_t waitTransferSignal(const sigset_t *signalSet, siginfo_t *signalInfo);

errorCode_t sendTransferSignal(pid_t receiverPid, int word);

#endif
