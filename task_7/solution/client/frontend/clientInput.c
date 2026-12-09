#include "clientInput.h"

#include "common/helpers.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

ServerRequest getUserCommand(char *line, size_t capacity)
{
    if (!readTextLine(stdin, line, capacity))
        return (ServerRequest){ .command = COM_INVALID };

    char *command = skipSpaces(line);

    char* argument = command;
    while (*argument != '\0' && !isspace((unsigned char)*argument))
        ++argument;
    if (*argument != '\0') {
        *argument = '\0';
        argument = skipSpaces(argument + 1);
    }

    bool hasArgument = *argument != '\0';
    for (size_t i = 0; i < commandCount; ++i) {
        if (strcmp(command, commandTable[i].name) == 0 &&
            hasArgument == commandTable[i].requiresArgument)
            return (ServerRequest){ .command = commandTable[i].command,
                                    .argument = argument };
    }

    return (ServerRequest){ .command = COM_INVALID };
}
