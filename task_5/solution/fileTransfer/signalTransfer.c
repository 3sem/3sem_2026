#include "transfer.h"

#include <stdio.h>

int sendFile(const char* inputFileName, size_t chunkSize)
{
    fprintf(stderr, "Signal sender is not implemented (%s, %zu bytes per chunk).\n",
            inputFileName, chunkSize);
    return -1;
}

int receiveFile(const char* outputFileName, size_t chunkSize)
{
    fprintf(stderr, "Signal receiver is not implemented (%s, %zu bytes per chunk).\n",
            outputFileName, chunkSize);
    return -1;
}
