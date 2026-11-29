#include "daemon-control.h"
#include "daemonCommands.h"

#include <arpa/inet.h>
#include <endian.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

static const DaemonCommandEntry commands[] = {
    {"STATUS", DAEMON_COMMAND_STATUS},
    {"SET_PERIOD", DAEMON_COMMAND_SET_PERIOD},
    {"DIFF", DAEMON_COMMAND_DIFF},
    {"SET_PID", DAEMON_COMMAND_SET_PID},
    {"STOP", DAEMON_COMMAND_STOP}
};

static int parseCommand(const char *command, DaemonRequest *request);
static int sendRequest(int fd, DaemonRequest request);
static int readCommandReply(int fd, DaemonCommand command);
static int readDiffReply(FILE *stream);

int sendDaemonCommand(const char *socketPath, const char *command)
{
    DaemonRequest request;
    if (parseCommand(command, &request) == -1)
        return -1;

    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    int pathLength = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", socketPath);
    if (pathLength <= 0 || (size_t)pathLength >= sizeof(addr.sun_path)) {
        fprintf(stderr, "Invalid control socket path: %s\n", socketPath);
        return -1;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd == -1) {
        perror("socket");
        return -1;
    }

    const struct timeval timeout = { .tv_sec = 5 };
    if ( setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1 ||
         setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == -1) {
        perror("control socket timeout");
    } else if (connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror(socketPath);
    } else if (sendRequest(fd, request) == 0) {
        return readCommandReply(fd, (DaemonCommand)request.code);
    }

    close(fd);
    return -1;
}

static int parseCommand(const char *command, DaemonRequest *request)
{
    const DaemonCommandEntry *entry = NULL;
    size_t nameLength = strcspn(command, " \t");
    const size_t commandCount = sizeof(commands) / sizeof(commands[0]);
    for (size_t i = 0; i < commandCount; ++i) {
        if (strlen(commands[i].name) == nameLength && strncmp(command, commands[i].name, nameLength) == 0) {
            entry = &commands[i];
            break;
        }
    }
    if (entry == NULL) {
        fprintf(stderr, "Unknown control command: %s\n", command);
        return -1;
    }

    *request = (DaemonRequest){ .code = (uint8_t)entry->code };
    const char *argument = command + nameLength;
    argument += strspn(argument, " \t");
    if (*argument == '\0') {
        if (entry->code == DAEMON_COMMAND_DIFF) {
            request->argument = 1;
            return 0;
        }
        if (!daemonCommandHasArgument(entry->code))
            return 0;
    } else if (daemonCommandHasArgument(entry->code) && *argument >= '0' && *argument <= '9') {
        char *end;
        errno = 0;
        unsigned long value = strtoul(argument, &end, 10);
        end += strspn(end, " \t");
        if (errno == 0 && *end == '\0' && value > 0 && value <= INT_MAX) {
            request->argument = (uint32_t)value;
            return 0;
        }
    }

    fprintf(stderr, "Invalid argument for %s\n", entry->name);
    return -1;
}

static int sendRequest(int fd, DaemonRequest request)
{
    uint8_t bytes[1 + sizeof(uint32_t)];
    bytes[0] = request.code;
    size_t length = 1;
    if (daemonCommandHasArgument((DaemonCommand)request.code)) {
        uint32_t argument = htonl(request.argument);
        memcpy(bytes + length, &argument, sizeof(argument));
        length += sizeof(argument);
    }

    size_t sent = 0;
    while (sent < length) {
        ssize_t count = send(fd, bytes + sent, length - sent, MSG_NOSIGNAL);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0) {
            perror("send control command");
            return -1;
        }
        sent += (size_t)count;
    }
    return 0;
}

static int readCommandReply(int fd, DaemonCommand command)
{
    FILE *stream = fdopen(fd, "r");
    if (stream == NULL) {
        perror("fdopen");
        close(fd);
        return -1;
    }

    char reply[DAEMON_REPLY_CAPACITY];
    int result = -1;
    int code = fgetc(stream);
    switch (code) {
        case DAEMON_REPLY_OK:
            if (command == DAEMON_COMMAND_STATUS) {
                if (fgets(reply, sizeof(reply), stream) == NULL || strchr(reply, '\n') == NULL)
                    fprintf(stderr, "No complete status from the monitor\n");
                else if (printf("OK %s", reply) >= 0)
                    result = 0;
            } else if (command == DAEMON_COMMAND_DIFF) {
                result = readDiffReply(stream);
            } else {
                result = puts("OK") == EOF ? -1 : 0;
            }
            break;
        case DAEMON_REPLY_UNKNOWN_COMMAND:
            fprintf(stderr, "Monitor rejected the command\n");
            break;
        case DAEMON_REPLY_INVALID_ARGUMENT:
            fprintf(stderr, "Monitor rejected the argument\n");
            break;
        case DAEMON_REPLY_FAILED:
            fprintf(stderr, "Monitor could not execute the command\n");
            break;
        case EOF:
            fprintf(stderr, "No reply from the monitor\n");
            break;
        default:
            fprintf(stderr, "Unknown monitor reply code: %d\n", code);
            break;
    }

    fclose(stream);
    return result;
}

static int readDiffReply(FILE *stream)
{
    uint64_t length;
    if (fread(&length, 1, sizeof(length), stream) == sizeof(length)) {
        uint64_t remaining = be64toh(length);
        char buffer[BUFSIZ];
        while (remaining > 0) {
            size_t wanted = remaining < sizeof(buffer) ? (size_t)remaining : sizeof(buffer);
            size_t count = fread(buffer, 1, wanted, stream);
            if (count != wanted)
                break;
            if (fwrite(buffer, 1, count, stdout) != count)
                return -1;
            remaining -= count;
        }
        if (remaining == 0)
            return 0;
    }
    fprintf(stderr, "Incomplete diff reply from the monitor\n");
    return -1;
}
