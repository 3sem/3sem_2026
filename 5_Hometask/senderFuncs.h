#ifndef SENDER_FUNCS_H
#define SENDER_FUNCS_H

#include "constants.h"

#include <signal.h>
#include <sys/types.h>

errorCode_t parseReceiverPid(const char *text, pid_t *receiverPid);

errorCode_t sendFile(const char *fileName, pid_t receiverPid, const sigset_t *signalSet);

#endif
