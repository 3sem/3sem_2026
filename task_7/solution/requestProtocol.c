#include "requestProtocol.h"

#include "common/helpers.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

const CommandDescription commandTable[] = {
    {"GET", COM_GET, true}
};

const size_t commandCount = sizeof(commandTable) / sizeof(commandTable[0]);

static const char *const errorHeaders[] = {
    [REPLY_UNKNOWN_COMMAND] = "ERR UNKNOWN_COMMAND",
    [REPLY_INVALID_ARGUMENT] = "ERR INVALID_ARGUMENT",
    [REPLY_FAILED] = "ERR FAILED",
    [REPLY_FILE_NOT_FOUND] = "ERR FILE_NOT_FOUND"
};

ServerReplyCode parseRequest(char *line, ServerRequest *request)
{
    *request = (ServerRequest){ .command = COM_INVALID };
    char *command = skipSpaces(line);
    char *end = command;
    while (*end != '\0' && !isspace((unsigned char)*end))
        ++end;

    size_t nameLength = (size_t)(end - command);
    const char *argument = skipSpaces(end);
    bool hasArgument = *argument != '\0';
    for (size_t i = 0; i < commandCount; ++i) {
        const CommandDescription *entry = &commandTable[i];
        if (strlen(entry->name) != nameLength || strncmp(command, entry->name, nameLength) != 0)
            continue;
        if (entry->requiresArgument != hasArgument)
            return REPLY_INVALID_ARGUMENT;
        *request = (ServerRequest){ .command = entry->command, .argument = argument };
        return REPLY_OK;
    }

    return REPLY_UNKNOWN_COMMAND;
}

int formatReply(char *header, size_t capacity, ServerReply reply)
{
    int length;
    if (reply.code == REPLY_OK)
        length = snprintf(header, capacity, "OK %" PRIu64 "\n", reply.size);
    else if ((size_t)reply.code < sizeof(errorHeaders) / sizeof(errorHeaders[0]))
        length = snprintf(header, capacity, "%s\n", errorHeaders[reply.code]);
    else
        return -1;
    return length < 0 || (size_t)length >= capacity ? -1 : length;
}

bool parseReply(const char *header, ServerReply *reply)
{
    if (strncmp(header, "OK ", 3) == 0 && isdigit((unsigned char)header[3])) {
        char *end;
        errno = 0;
        uintmax_t size = strtoumax(header + 3, &end, 10);
        if (errno == ERANGE || size > UINT64_MAX || *end != '\0')
            return false;
        *reply = (ServerReply){ .code = REPLY_OK, .size = size };
        return true;
    }

    for (size_t i = 1; i < sizeof(errorHeaders) / sizeof(errorHeaders[0]); ++i) {
        if (strcmp(header, errorHeaders[i]) == 0) {
            *reply = (ServerReply){ .code = (ServerReplyCode)i };
            return true;
        }
    }
    return false;
}
