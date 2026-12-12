#include "requestProtocol.h"

#include "common/helpers.h"

#include <ctype.h>
#include <string.h>

const CommandDescription commandTable[] = {
    {"GET", COM_GET, true}
};

const size_t commandCount = sizeof(commandTable) / sizeof(commandTable[0]);

ServerRequest parseRequest(char *line)
{
    char *command = skipSpaces(line);
    char *end = command;
    while (*end != '\0' && !isspace((unsigned char)*end))
        ++end;

    size_t nameLength = (size_t)(end - command);
    const char *argument = skipSpaces(end);
    bool hasArgument = *argument != '\0';
    for (size_t i = 0; i < commandCount; ++i) {
        const CommandDescription *entry = &commandTable[i];
        if (strlen(entry->name) == nameLength &&
            strncmp(command, entry->name, nameLength) == 0 &&
            entry->requiresArgument == hasArgument)
            return (ServerRequest){ .command = entry->command, .argument = argument };
    }

    return (ServerRequest){ .command = COM_INVALID };
}
