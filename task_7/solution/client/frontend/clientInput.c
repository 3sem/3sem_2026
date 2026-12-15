#include "clientInput.h"

#include "common/helpers.h"

#include <stdio.h>

ServerRequest getUserCommand(char *line, size_t capacity)
{
    ServerRequest request;
    if (!readTextLine(stdin, line, capacity) || parseRequest(line, &request) != REPLY_OK)
        return (ServerRequest){ .command = COM_INVALID };
    return request;
}
