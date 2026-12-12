#ifndef REQUEST_PROTOCOL_H
#define REQUEST_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    COM_GET = 0,
    COM_INVALID
} ServerCommand;

typedef struct {
    const char *name;
    ServerCommand command;
    bool requiresArgument;
} CommandDescription;

extern const CommandDescription commandTable[];
extern const size_t commandCount;

enum { MAX_COMMAND_LENGTH = 4095 };

typedef struct {
    ServerCommand command;
    const char *argument;
} ServerRequest;

ServerRequest parseRequest(char *line);

typedef enum {
    REPLY_OK = 0,
    REPLY_UNKNOWN_COMMAND = 1,
    REPLY_INVALID_ARGUMENT = 2,
    REPLY_FAILED = 3
} ServerReplyCode;

#endif /* REQUEST_PROTOCOL_H */
