#include "clientInput.h"

#include "common/helpers.h"

#include <stdio.h>

ServerRequest getUserCommand(char *line, size_t capacity)
{
    if (!readTextLine(stdin, line, capacity))
        return (ServerRequest){ .command = COM_INVALID };

    return parseRequest(line);
}
