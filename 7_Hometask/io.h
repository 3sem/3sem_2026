#ifndef IO_H
#define IO_H

#include <stddef.h>

#include "consts.h"

errorCode_t readInBuffer(int fd, void *buffer, size_t numBytes);

errorCode_t writeFromBuffer(int fd, const void *buffer, size_t numBytes);

#endif
