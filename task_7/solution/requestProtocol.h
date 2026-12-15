#ifndef REQUEST_PROTOCOL_H
#define REQUEST_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

typedef enum {
    REPLY_OK = 0,
    REPLY_UNKNOWN_COMMAND = 1,
    REPLY_INVALID_ARGUMENT = 2,
    REPLY_FAILED = 3,
    REPLY_FILE_NOT_FOUND
} ServerReplyCode;

/* On success, request->argument borrows storage from line. */
ServerReplyCode parseRequest(char *line, ServerRequest *request);

enum { REPLY_HEADER_CAPACITY = 64 };

typedef struct {
    ServerReplyCode code;
    uint64_t size;
} ServerReply;

/* OK <size>\n followed by size bytes, or ERR <reason>\n without a body. */
int formatReply(char *header, size_t capacity, ServerReply reply);
bool parseReply(const char *header, ServerReply *reply);

#endif /* REQUEST_PROTOCOL_H */
