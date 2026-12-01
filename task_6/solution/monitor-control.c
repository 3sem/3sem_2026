#define _GNU_SOURCE

#include "monitor-control.h"
#include "monitor-protocol.h"
#include "common/ipc/unixSocket.h"

#include <arpa/inet.h>
#include <endian.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum {
    CONTROL_SOCKET_BACKLOG = 4,
    CONTROL_CLIENT_TIMEOUT_MS = 5000,
    MILLISECONDS_PER_SECOND = 1000,
    NANOSECONDS_PER_MILLISECOND = 1000000
};

static bool receiveControlRequest(MonitorControl *control, CwdWatch *watch);
static void closeControlClient(ControlClient *client);
static void commandsHandler(MonitorControl *control, CwdWatch *watch, MonitorRequest request);
static int sendControlBytes(int fd, const uint8_t *bytes, size_t length);
static void sendControlReply(int fd, MonitorReplyCode code, const char *payload);
static void startDiffReply(const CwdWatch *watch, ControlClient *client, uint32_t sampleCount);
static bool sendDiffChunk(ControlClient *client);

int64_t monitorNowMs(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("clock_gettime");
        return -1;
    }
    return (int64_t)now.tv_sec * MILLISECONDS_PER_SECOND +
           now.tv_nsec / NANOSECONDS_PER_MILLISECOND;
}

int openMonitorControl(MonitorControl *control, const char *socketPath, int periodMs)
{
    int listenerFd = -1;
    if (socketPath != NULL) {
        listenerFd = openUnixStreamListener(socketPath, CONTROL_SOCKET_BACKLOG);
        if (listenerFd == -1)
            return -1;
    }

    *control = (MonitorControl){
        .listenerFd = listenerFd,
        .socketPath = socketPath,
        .client = { .fd = -1 },
        .periodMs = periodMs
    };
    return 0;
}

int pollMonitorControl(MonitorControl *control, CwdWatch *watch, int64_t now)
{
    ControlClient *client = &control->client;
    int timeoutMs = now < control->nextSample ? (int)(control->nextSample - now) : 0;

    if (client->fd >= 0 && now >= client->deadline)
        closeControlClient(client);

    if (client->fd >= 0 && client->deadline - now < timeoutMs)
        timeoutMs = (int)(client->deadline - now);

    bool sendingDiff = client->fd >= 0 && client->diffOffset < client->diffEnd;
    struct pollfd watched = {
        .fd = client->fd >= 0 ? client->fd : control->listenerFd,
        .events = sendingDiff ? POLLOUT : POLLIN
    };
    int ready = poll(&watched, 1, timeoutMs);
    if (ready == -1 && errno != EINTR) {
        perror("poll");
        return -1;
    }
    if (ready <= 0)
        return 0;

    if (client->fd >= 0) {
        if (sendingDiff) {
            if ((watched.revents & POLLOUT) && sendDiffChunk(client))
                return 0;
        } else if ((watched.revents & (POLLIN | POLLHUP)) && receiveControlRequest(control, watch)) {
            return 0;
        }
        closeControlClient(client);
        return 0;
    }

    if (!(watched.revents & POLLIN)) {
        fprintf(stderr, "Control listener stopped\n");
        return -1;
    }

    int fd = accept4(control->listenerFd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd == -1) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK || errno == ECONNABORTED)
            return 0;
        perror("accept4");
        return -1;
    }

    int64_t acceptedAt = monitorNowMs();
    if (acceptedAt == -1) {
        close(fd);
        return -1;
    }
    *client = (ControlClient){ .fd = fd, .deadline = acceptedAt + CONTROL_CLIENT_TIMEOUT_MS };
    return 0;
}

void closeMonitorControl(MonitorControl *control)
{
    closeControlClient(&control->client);
    if (control->listenerFd >= 0) {
        close(control->listenerFd);
        unlink(control->socketPath);
        control->listenerFd = -1;
    }
}

static void closeControlClient(ControlClient *client)
{
    if (client->fd >= 0)
        close(client->fd);
    client->fd = -1;
}

static bool receiveControlRequest(MonitorControl *control, CwdWatch *watch)
{
    ControlClient *client = &control->client;
    size_t length = 1;
    if (client->received > 0 && monitorCommandHasArgument((MonitorCommand)client->request[0]))
        length = sizeof(client->request);

    ssize_t count = recv(client->fd, client->request + client->received,
                         length - client->received, 0);
    if (count == -1)
        return errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK;
    if (count == 0)
        return false;
    client->received += (size_t)count;

    MonitorRequest request = { .code = client->request[0] };
    if (monitorCommandHasArgument((MonitorCommand)request.code)) {
        if (client->received < sizeof(client->request))
            return true;
        memcpy(&request.argument, client->request + 1, sizeof(request.argument));
        request.argument = ntohl(request.argument);
    }

    commandsHandler(control, watch, request);
    return client->diffOffset < client->diffEnd;
}

static void commandsHandler(MonitorControl *control, CwdWatch *watch, MonitorRequest request)
{
    ControlClient *client = &control->client;
    MonitorCommand command = (MonitorCommand)request.code;
    if (monitorCommandHasArgument(command) && (request.argument == 0 || request.argument > INT_MAX)) {
        sendControlReply(client->fd, MONITOR_REPLY_INVALID_ARGUMENT, NULL);
        return;
    }

    char status[MONITOR_REPLY_CAPACITY];
    MonitorReplyCode result = MONITOR_REPLY_OK;
    const char *payload = NULL;

    switch (command) {
        case MONITOR_COMMAND_STATUS:
            snprintf(status, sizeof(status), "daemon=%ld target=%ld period_ms=%d\n",
                     (long)getpid(), (long)cwdWatchPid(watch), control->periodMs);
            payload = status;
            break;
        case MONITOR_COMMAND_SET_PERIOD: {
            int64_t now = monitorNowMs();
            if (now == -1) {
                result = MONITOR_REPLY_FAILED;
                break;
            }
            control->periodMs = (int)request.argument;
            control->nextSample = now + control->periodMs;
            break;
        }
        case MONITOR_COMMAND_DIFF:
            startDiffReply(watch, client, request.argument);
            return;
        case MONITOR_COMMAND_SET_PID: {
            pid_t targetPid = (pid_t)request.argument;
            if (targetPid == cwdWatchPid(watch))
                break;
            if (switchCwdWatch(watch, targetPid) == -1) {
                result = MONITOR_REPLY_FAILED;
                break;
            }
            control->nextSample = 0;
            break;
        }
        case MONITOR_COMMAND_STOP:
            control->stopping = true;
            break;
        default:
            result = MONITOR_REPLY_UNKNOWN_COMMAND;
            break;
    }
    sendControlReply(client->fd, result, payload);
}

static void sendControlReply(int fd, MonitorReplyCode code, const char *payload)
{
    uint8_t reply[MONITOR_REPLY_CAPACITY];
    size_t payloadLength = payload != NULL ? strlen(payload) : 0;
    if (payloadLength >= sizeof(reply))
        return;

    reply[0] = (uint8_t)code;
    if (payloadLength > 0)
        memcpy(reply + 1, payload, payloadLength);

    sendControlBytes(fd, reply, 1 + payloadLength);
}

static int sendControlBytes(int fd, const uint8_t *bytes, size_t length)
{
    size_t sent = 0;
    while (sent < length) {
        ssize_t count = send(fd, bytes + sent, length - sent, MSG_NOSIGNAL);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0)
            return -1;
        sent += (size_t)count;
    }
    return 0;
}

static void startDiffReply(const CwdWatch *watch, ControlClient *client, uint32_t sampleCount)
{
    CwdJournalRange range = cwdWatchSampleRange(watch, sampleCount);
    uint64_t encodedLength = htobe64((uint64_t)(range.end - range.start));
    uint8_t header[1 + sizeof(encodedLength)] = { MONITOR_REPLY_OK };
    memcpy(header + 1, &encodedLength, sizeof(encodedLength));

    if (sendControlBytes(client->fd, header, sizeof(header)) == 0) {
        client->diffFd = range.fd;
        client->diffOffset = range.start;
        client->diffEnd = range.end;
    }
}

static bool sendDiffChunk(ControlClient *client)
{
    char buffer[BUFSIZ];
    off_t remaining = client->diffEnd - client->diffOffset;
    size_t length = remaining < (off_t)sizeof(buffer) ? (size_t)remaining : sizeof(buffer);
    ssize_t count = pread(client->diffFd, buffer, length, client->diffOffset);
    if (count <= 0)
        return count == -1 && errno == EINTR;

    ssize_t sent = send(client->fd, buffer, (size_t)count, MSG_NOSIGNAL);
    if (sent <= 0)
        return sent == -1 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK);

    client->diffOffset += sent;
    int64_t now = monitorNowMs();
    if (now == -1)
        return false;
    client->deadline = now + CONTROL_CLIENT_TIMEOUT_MS;
    return client->diffOffset < client->diffEnd;
}
