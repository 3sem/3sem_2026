#ifndef SIGNAL_H
#define SIGNAL_H

#include "fileBuffer.h"

#include <sys/types.h>

int sigSend(pid_t receiverPid, const FileBuffer *buffer);
int sigRead(pid_t senderPid, FileBuffer *buffer);
int sigConfirmWrite(pid_t senderPid, int writeResult);

int sigPrepare();

#endif /* SIGNAL_H */
