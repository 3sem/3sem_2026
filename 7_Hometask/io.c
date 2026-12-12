#include <assert.h>
#include <unistd.h>
#include <errno.h>

#include "io.h"

errorCode_t readInBuffer(int fd, void *buffer, size_t numBytes) {
    assert(buffer);

    size_t readBytes = 0;
    char *bufPos = buffer;

    while (readBytes != numBytes) {
        ssize_t result = read(fd, bufPos, numBytes - readBytes);

        if (result == 0) {
            return errEOF;
        }
        if (result == -1) {
            if (errno == EINTR) {
                continue;
            }
            return errREAD;
        }

        readBytes += (size_t)result;
        bufPos += result;
    }

    return errSUCCESS;
}

errorCode_t writeFromBuffer(int fd, const void *buffer, size_t numBytes) {
    assert(buffer);

    size_t wroteBytes = 0;
    const char *bufPos = buffer;

    while (wroteBytes != numBytes) {
        ssize_t result = write(fd, bufPos, numBytes - wroteBytes);

        if (result == 0) {
            return errWRITE;
        }
        if (result == -1) {
            if (errno == EINTR) {
                continue;
            }
            return errWRITE;
        }

        wroteBytes += (size_t)result;
        bufPos += result;
    }

    return errSUCCESS;
}

errorCode_t copyBytes(int fromFd, int toFd, int64_t size) {
    char buffer[TRANSFER_BUFFER_SIZE];

    while (size > 0) {
        size_t chunkSize = size < (int64_t)sizeof(buffer) ? (size_t)size : sizeof(buffer);
        errorCode_t result = readInBuffer(fromFd, buffer, chunkSize);
        if (result == errSUCCESS) {
            result = writeFromBuffer(toFd, buffer, chunkSize);
        }
        if (result != errSUCCESS) {
            return result;
        }
        size -= (int64_t)chunkSize;
    }
    return errSUCCESS;
}
