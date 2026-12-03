#ifndef RECEIVER_FUNCS_H
#define RECEIVER_FUNCS_H

#include "constants.h"

#include <signal.h>

errorCode_t receiveFile(const sigset_t *signalSet, const char *fileName);

#endif
