#ifndef SENDER_FUNCS_H
#define SENDER_FUNCS_H

#include "constants.h"

ExitCode sendFile(const char *fileName, pid_t receiverPid, sigset_t signalSet);

#endif
