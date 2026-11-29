#define _GNU_SOURCE

#include "monitor.h"

#include "common/linuxCmd.h"
#include "common/daemon/daemonCommands.h"

#include <arpa/inet.h>
#include <endian.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <inttypes.h>

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
    PROC_PATH_CAPACITY = 64,
    ENCODING_NAME_CAPACITY = 32,
    DIFF_LINE_CAPACITY = 4096,
    CONTROL_SOCKET_BACKLOG = 4,
    CONTROL_CLIENT_TIMEOUT_MS = 5000,
    MILLISECONDS_PER_SECOND = 1000,
    NANOSECONDS_PER_MILLISECOND = 1000000,
    DEFAULT_SAMPLE_INTERVAL_MS = 1000,
    INITIAL_SAMPLE_INDEX_CAPACITY = 64
};

static const char PENDING_COPY_TEMPLATE[] = ".backup-pending-XXXXXX";

typedef struct {
    pid_t targetPid;
    DIR *directory;
    char path[PATH_MAX];
    char backupPath[PATH_MAX];
    char workingPath[PATH_MAX];
    char pendingPath[sizeof(PENDING_COPY_TEMPLATE)];
    FILE *journal;
    DIR *pending;
    int workingFd;
    off_t *sampleEnds;
    size_t sampleCount;
    size_t sampleCapacity;
} CwdWatch;

typedef struct {
    CwdWatch watch;
    int periodMs;
    int64_t nextSample;
    bool stopping;
} MonitorState;

typedef struct {
    size_t regularFileCount;
    size_t textFileCount;
} CwdSample;

typedef struct {
    int fd;
    int64_t deadline;
    uint8_t request[1 + sizeof(uint32_t)];
    size_t received;
    off_t diffOffset;
    off_t diffEnd;
} ControlClient;

static int bindCwd(CwdWatch *watch, pid_t targetPid);
static int startWatch(CwdWatch *watch, pid_t targetPid);
static void closeCwd(CwdWatch *watch);
static int monitorCwd(MonitorState *state, int controlFd);
static int openControlSocket(const char *path);
static int64_t monotonicMilliseconds(void);
static int pollControlSocket(MonitorState *state, int listenerFd, ControlClient *client,
                             int64_t now, int timeoutMs);
static bool receiveControlRequest(MonitorState *state, ControlClient *client);
static void commandsHandler(MonitorState *state, ControlClient *client, DaemonRequest request);
static int sendControlBytes(int fd, const uint8_t *bytes, size_t length);
static void sendControlReply(int fd, DaemonReplyCode code, const char *payload);
static void startDiffReply(const CwdWatch *watch, ControlClient *client, uint32_t sampleCount);
static bool sendDiffChunk(const CwdWatch *watch, ControlClient *client);

static int openCopyDirectories(CwdWatch *watch, DIR **pending);

static int recordFileChange(CwdWatch *watch, int cwdFd, int pendingFd, const char *name);
static int recordDeletedFiles(const CwdWatch *watch, int pendingFd);
static int writeCwdSample(CwdWatch *watch, int pendingFd, size_t sampleNumber);
static int saveCwdSample(CwdWatch *watch);
static int saveInitialCopy(CwdWatch *watch, char *backupPath);
static int copyBackupFile(int cwdFd, int backupFd, const char *name);
static int finishPendingCopies(DIR *pending, int workingFd);

static int printFileDiff(int cwdFd, const char *oldPath, const char *name, FILE *destination);
static int isRegularTextFile(int cwdFd, const char *fileName);

static int writeCreatedFile(FILE *journal, int pendingFd, const char *name);


int runMonitor(void *context)
{
    const MonitorContext *config = context;
    MonitorState state = { .periodMs = DEFAULT_SAMPLE_INTERVAL_MS };

    int controlFd = -1;
    if (config->socketPath != NULL) {
        controlFd = openControlSocket(config->socketPath);
        if (controlFd == -1)
            return -1;
    }

    int result = startWatch(&state.watch, config->targetPid);
    if (result == 0)
        result = monitorCwd(&state, controlFd);

    if (controlFd >= 0) {
        close(controlFd);
        unlink(config->socketPath);
    }
    closeCwd(&state.watch);
    return result;
}

static int openControlSocket(const char *path)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    int length = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (length <= 0 || (size_t)length >= sizeof(addr.sun_path)) {
        fprintf(stderr, "Invalid control socket path: %s\n", path);
        return -1;
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd == -1) {
        perror("socket");
        return -1;
    }
    if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror(path);
        close(fd);
        return -1;
    }
    if (listen(fd, CONTROL_SOCKET_BACKLOG) == -1) {
        perror("listen");
        close(fd);
        unlink(path);
        return -1;
    }

    return fd;
}

static void closeCwd(CwdWatch *watch)
{
    if (watch->pending != NULL) {
        finishPendingCopies(watch->pending, -1);
        closedir(watch->pending);
        rmdir(watch->pendingPath);
        close(watch->workingFd);
    }

    if (watch->journal != NULL && fclose(watch->journal) == EOF)
        perror("fclose journal");
    watch->journal = NULL;

    if (watch->directory != NULL && closedir(watch->directory) == -1)
        perror("closedir");
    free(watch->sampleEnds);
    *watch = (CwdWatch){0};
}

static int bindCwd(CwdWatch *watch, pid_t targetPid)
{
    char procPath[PROC_PATH_CAPACITY];
    snprintf(procPath, sizeof(procPath), "/proc/%ld/cwd", (long)targetPid);

    CwdWatch next = { .targetPid = targetPid };
    next.directory = opendir(procPath);
    if (next.directory == NULL) {
        perror(procPath);
        return -1;
    }

    snprintf(procPath, sizeof(procPath), "/proc/self/fd/%d", dirfd(next.directory));
    ssize_t length = readlink(procPath, next.path, sizeof(next.path));

    if (length == -1) {
        perror(procPath);
        closeCwd(&next);
        return -1;
    }

    if ((size_t)length == sizeof(next.path)) {
        fprintf(stderr, "Working directory path is too long\n");
        closeCwd(&next);
        return -1;
    }

    next.path[length] = '\0';

    closeCwd(watch);
    *watch = next;
    return 0;
}

static int startWatch(CwdWatch *watch, pid_t targetPid)
{
    if (bindCwd(watch, targetPid) == -1)
        return -1;

    char backupPath[] = "backup-XXXXXX";
    if (saveInitialCopy(watch, backupPath) == -1)
        return -1;
    if (realpath(backupPath, watch->backupPath) == NULL) {
        perror(backupPath);
        return -1;
    }

    char journalPath[sizeof(backupPath) + sizeof(".log") - 1];
    snprintf(journalPath, sizeof(journalPath), "%s.log", backupPath);
    watch->journal = fopen(journalPath, "w+xe");
    if (watch->journal == NULL) {
        perror(journalPath);
        return -1;
    }

    watch->workingFd = openCopyDirectories(watch, &watch->pending);
    return watch->workingFd == -1 ? -1 : 0;
}

static int readCwdSample(CwdWatch *watch, CwdSample *sample, int backupFd, int pendingFd)
{
    int cwdFd = dirfd(watch->directory);
    struct stat journalInfo;
    if (backupFd < 0 && fstat(fileno(watch->journal), &journalInfo) == -1) {
        perror("journal");
        return -1;
    }
    sample->regularFileCount = 0;
    sample->textFileCount = 0;

    rewinddir(watch->directory);

    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(watch->directory);

        if (entry == NULL) {
            if (errno == 0)
                return 0;

            perror("readdir");
            return -1;
        }

        struct stat info;
        if (fstatat(cwdFd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
            if (errno == ENOENT)
                continue;

            perror(entry->d_name);
            return -1;
        }

        if (backupFd < 0 && info.st_dev == journalInfo.st_dev && info.st_ino == journalInfo.st_ino)
            continue;

        if (S_ISREG(info.st_mode)) {
            ++sample->regularFileCount;

            if (isRegularTextFile(cwdFd, entry->d_name)) {
                ++sample->textFileCount;

                if (backupFd >= 0) {
                    if (copyBackupFile(cwdFd, backupFd, entry->d_name) == -1)
                        return -1;
                } else if (recordFileChange(watch, cwdFd, pendingFd, entry->d_name) == -1) {
                    return -1;
                }
            }
        }
    }
}

static int monitorCwd(MonitorState *state, int controlFd)
{
    ControlClient client = { .fd = -1 };

    while (!state->stopping) {
        int64_t now = monotonicMilliseconds();
        if (now == -1)
            break;

        int timeoutMs = now < state->nextSample ? (int)(state->nextSample - now) : 0;
        if (pollControlSocket(state, controlFd, &client, now, timeoutMs) == -1 || state->stopping)
            break;

        now = monotonicMilliseconds();
        if (now == -1)
            break;
        if (now < state->nextSample)
            continue;

        if (saveCwdSample(&state->watch) == -1)
            break;

        state->nextSample = now + state->periodMs;
    }

    if (client.fd >= 0)
        close(client.fd);
    return state->stopping ? 0 : -1;
}

static int64_t monotonicMilliseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("clock_gettime");
        return -1;
    }
    return (int64_t)now.tv_sec * MILLISECONDS_PER_SECOND +
           now.tv_nsec / NANOSECONDS_PER_MILLISECOND;
}

static int pollControlSocket(MonitorState *state, int listenerFd, ControlClient *client,
                             int64_t now, int timeoutMs)
{
    if (client->fd >= 0 && now >= client->deadline) {
        close(client->fd);
        client->fd = -1;
    }

    if (client->fd >= 0 && client->deadline - now < timeoutMs)
        timeoutMs = (int)(client->deadline - now);

    bool sendingDiff = client->fd >= 0 && client->diffOffset < client->diffEnd;
    struct pollfd watched = {
        .fd = client->fd >= 0 ? client->fd : listenerFd,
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
            if ((watched.revents & POLLOUT) && sendDiffChunk(&state->watch, client))
                return 0;
        } else if ((watched.revents & (POLLIN | POLLHUP)) && receiveControlRequest(state, client)) {
            return 0;
        }
        close(client->fd);
        client->fd = -1;
        return 0;
    }

    if (!(watched.revents & POLLIN)) {
        fprintf(stderr, "Control listener stopped\n");
        return -1;
    }

    int fd = accept4(listenerFd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd == -1) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK || errno == ECONNABORTED)
            return 0;
        perror("accept4");
        return -1;
    }

    int64_t acceptedAt = monotonicMilliseconds();
    if (acceptedAt == -1) {
        close(fd);
        return -1;
    }
    *client = (ControlClient){ .fd = fd, .deadline = acceptedAt + CONTROL_CLIENT_TIMEOUT_MS };
    return 0;
}

static bool receiveControlRequest(MonitorState *state, ControlClient *client)
{
    size_t length = 1;
    if (client->received > 0 && daemonCommandHasArgument((DaemonCommand)client->request[0]))
        length = sizeof(client->request);

    ssize_t count = recv(client->fd, client->request + client->received,
                         length - client->received, 0);
    if (count == -1)
        return errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK;
    if (count == 0)
        return false;
    client->received += (size_t)count;

    DaemonRequest request = { .code = client->request[0] };
    if (daemonCommandHasArgument((DaemonCommand)request.code)) {
        if (client->received < sizeof(client->request))
            return true;
        memcpy(&request.argument, client->request + 1, sizeof(request.argument));
        request.argument = ntohl(request.argument);
    }

    commandsHandler(state, client, request);
    return client->diffOffset < client->diffEnd;
}

static void commandsHandler(MonitorState *state, ControlClient *client, DaemonRequest request)
{
    DaemonCommand command = (DaemonCommand)request.code;
    if (daemonCommandHasArgument(command) && (request.argument == 0 || request.argument > INT_MAX)) {
        sendControlReply(client->fd, DAEMON_REPLY_INVALID_ARGUMENT, NULL);
        return;
    }

    char status[DAEMON_REPLY_CAPACITY];
    DaemonReplyCode result = DAEMON_REPLY_OK;
    const char *payload = NULL;

    switch (command) {
        case DAEMON_COMMAND_STATUS:
            snprintf(status, sizeof(status), "daemon=%ld target=%ld period_ms=%d\n",
                     (long)getpid(), (long)state->watch.targetPid, state->periodMs);
            payload = status;
            break;
        case DAEMON_COMMAND_SET_PERIOD: {
            int64_t now = monotonicMilliseconds();
            if (now == -1) {
                result = DAEMON_REPLY_FAILED;
                break;
            }
            state->periodMs = (int)request.argument;
            state->nextSample = now + state->periodMs;
            break;
        }
        case DAEMON_COMMAND_DIFF:
            startDiffReply(&state->watch, client, request.argument);
            return;
        case DAEMON_COMMAND_SET_PID: {
            if ((pid_t)request.argument == state->watch.targetPid)
                break;

            CwdWatch next = {0};
            if (startWatch(&next, (pid_t)request.argument) == -1) {
                closeCwd(&next);
                result = DAEMON_REPLY_FAILED;
                break;
            }
            closeCwd(&state->watch);
            state->watch = next;
            state->nextSample = 0;
            break;
        }
        case DAEMON_COMMAND_STOP:
            state->stopping = true;
            break;
        default:
            result = DAEMON_REPLY_UNKNOWN_COMMAND;
            break;
    }
    sendControlReply(client->fd, result, payload);
}

static void sendControlReply(int fd, DaemonReplyCode code, const char *payload)
{
    uint8_t reply[DAEMON_REPLY_CAPACITY];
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
    size_t firstSample = watch->sampleCount > sampleCount ? watch->sampleCount - sampleCount : 0;
    off_t start = firstSample > 0 ? watch->sampleEnds[firstSample - 1] : 0;
    off_t end = watch->sampleCount > 0 ? watch->sampleEnds[watch->sampleCount - 1] : 0;
    uint64_t encodedLength = htobe64((uint64_t)(end - start));
    uint8_t header[1 + sizeof(encodedLength)] = { DAEMON_REPLY_OK };
    memcpy(header + 1, &encodedLength, sizeof(encodedLength));

    if (sendControlBytes(client->fd, header, sizeof(header)) == 0) {
        client->diffOffset = start;
        client->diffEnd = end;
    }
}

static bool sendDiffChunk(const CwdWatch *watch, ControlClient *client)
{
    char buffer[BUFSIZ];
    off_t remaining = client->diffEnd - client->diffOffset;
    size_t length = remaining < (off_t)sizeof(buffer) ? (size_t)remaining : sizeof(buffer);
    ssize_t count = pread(fileno(watch->journal), buffer, length, client->diffOffset);
    if (count <= 0)
        return count == -1 && errno == EINTR;

    ssize_t sent = send(client->fd, buffer, (size_t)count, MSG_NOSIGNAL);
    if (sent <= 0)
        return sent == -1 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK);

    client->diffOffset += sent;
    int64_t now = monotonicMilliseconds();
    if (now == -1)
        return false;
    client->deadline = now + CONTROL_CLIENT_TIMEOUT_MS;
    return client->diffOffset < client->diffEnd;
}

static int openCopyDirectories(CwdWatch *watch, DIR **pending)
{
    int length = snprintf(watch->workingPath, sizeof(watch->workingPath), "%s.work",
                          watch->backupPath);
    if (length < 0 || (size_t)length >= sizeof(watch->workingPath))
        return -1;

    if (mkdir(watch->workingPath, 0700) == -1) {
        perror(watch->workingPath);
        return -1;
    }

    int workingFd = open(watch->workingPath, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (workingFd == -1) {
        perror(watch->workingPath);
        return -1;
    }

    CwdWatch initial = { .directory = opendir(watch->backupPath) };
    if (initial.directory == NULL) {
        perror(watch->backupPath);
        close(workingFd);
        return -1;
    }

    CwdSample sample;
    int result = readCwdSample(&initial, &sample, workingFd, -1);
    closedir(initial.directory);

    if (result == -1) {
        close(workingFd);
        return -1;
    }

    strcpy(watch->pendingPath, PENDING_COPY_TEMPLATE);
    if (mkdtemp(watch->pendingPath) == NULL) {
        perror("mkdtemp");
        close(workingFd);
        return -1;
    }

    *pending = opendir(watch->pendingPath);
    if (*pending == NULL) {
        perror(watch->pendingPath);
        rmdir(watch->pendingPath);
        close(workingFd);
        return -1;
    }

    return workingFd;
}

static int writeCwdSample(CwdWatch *watch, int pendingFd, size_t sampleNumber)
{
    FILE *journal = watch->journal;

    if (fprintf(journal, "SAMPLE %zu %jd\n", sampleNumber, (intmax_t)time(NULL)) < 0) {
        perror("journal");
        return -1;
    }

    CwdSample sample;
    if (readCwdSample(watch, &sample, -1, pendingFd) == -1)
        return -1;

    if (recordDeletedFiles(watch, pendingFd) == -1)
        return -1;

    if (fputs("END\n", journal) == EOF || fflush(journal) == EOF) {
        perror("journal");
        return -1;
    }
    return 0;
}

static int saveCwdSample(CwdWatch *watch)
{
    if (watch->sampleCount == watch->sampleCapacity) {
        size_t capacity = watch->sampleCapacity == 0 ? INITIAL_SAMPLE_INDEX_CAPACITY
                                                    : watch->sampleCapacity * 2;
        if (capacity < watch->sampleCapacity) {
            fprintf(stderr, "Sample index is too large\n");
            return -1;
        }
        off_t *sampleEnds = reallocarray(watch->sampleEnds, capacity, sizeof(*sampleEnds));
        if (sampleEnds == NULL) {
            perror("sample index");
            return -1;
        }
        watch->sampleEnds = sampleEnds;
        watch->sampleCapacity = capacity;
    }

    if (writeCwdSample(watch, dirfd(watch->pending), watch->sampleCount + 1) == -1)
        return -1;

    off_t end = ftello(watch->journal);
    if (end == -1) {
        perror("journal position");
        return -1;
    }
    if (finishPendingCopies(watch->pending, watch->workingFd) == -1)
        return -1;

    watch->sampleEnds[watch->sampleCount++] = end;
    return 0;
}

static int isRegularTextFile(int cwdFd, const char *fileName)
{
    static const char *const supportedEncodings[] = {"us-ascii", "utf-8"};
    const size_t encodingCount = sizeof(supportedEncodings) / sizeof(supportedEncodings[0]);

    char *const argv[] = {"file", "-b", "--mime-encoding", "--", (char *)fileName, NULL};
    int outputFd;
    pid_t curPid = spawnCommandWithStdout(cwdFd, argv, &outputFd);
    if (curPid < 0) {
        return 0;
    }

    char encoding[ENCODING_NAME_CAPACITY];
    int isText = 0;
    FILE *stream = fdopen(outputFd, "r");

    if (stream != NULL) {
        if (fgets(encoding, sizeof(encoding), stream) != NULL) {
            encoding[strcspn(encoding, "\n")] = '\0';
            for (size_t i = 0; i < encodingCount; ++i) {
                if (strcmp(encoding, supportedEncodings[i]) == 0) {
                    isText = 1;
                    break;
                }
            }
        }
        fclose(stream);
    } else {
        perror("fdopen");
        close(outputFd);
    }

    waitpid(curPid, NULL, 0);

    return isText;
}

static int saveInitialCopy(CwdWatch *watch, char *backupPath)
{
    if (mkdtemp(backupPath) == NULL) {
        perror("mkdtemp");
        return -1;
    }

    DIR *backup = opendir(backupPath);
    if (backup == NULL) {
        perror(backupPath);
        rmdir(backupPath);
        return -1;
    }

    CwdSample sample;
    int backupFd = dirfd(backup);
    int result = readCwdSample(watch, &sample, backupFd, -1);

    if (result == -1) {
        struct dirent *entry;
        while ((entry = readdir(backup)) != NULL) {
            if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
                unlinkat(backupFd, entry->d_name, 0);
        }
        closedir(backup);
        rmdir(backupPath);
        return -1;
    }

    closedir(backup);
    printf("Initial backup: %s\n", backupPath);
    return 0;
}

static int copyBackupFile(int cwdFd, int backupFd, const char *name)
{
    int source = openat(cwdFd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (source == -1) {
        if (errno == ENOENT)
            return 1;
        perror(name);
        return -1;
    }

    int destination = openat(backupFd, name, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (destination == -1) {
        perror(name);
        close(source);
        return -1;
    }

    const size_t copyChunkSize = 64 * 1024;
    ssize_t copied;

    do {
        copied = sendfile(destination, source, NULL, copyChunkSize);
    } while (copied > 0 || (copied == -1 && errno == EINTR));

    if (copied == -1)
        perror(name);

    close(source);
    if (close(destination) == -1) {
        perror(name);
        return -1;
    }
    return copied == -1 ? -1 : 0;
}

static int recordFileChange(CwdWatch *watch, int cwdFd, int pendingFd, const char *name)
{
    char oldPath[PATH_MAX];
    int length = snprintf(oldPath, sizeof(oldPath), "%s/%s", watch->workingPath, name);
    if (length < 0 || (size_t)length >= sizeof(oldPath))
        return -1;

    int isNew = access(oldPath, F_OK) == -1;
    if (isNew && errno != ENOENT) {
        perror(oldPath);
        return -1;
    }

    int copied = copyBackupFile(cwdFd, pendingFd, name);
    if (copied != 0)
        return copied == -1 ? -1 : 0;

    if (isRegularTextFile(pendingFd, name)) {
        if (isNew) {
            return writeCreatedFile(watch->journal, pendingFd, name);
        }

        int diffResult = printFileDiff(pendingFd, oldPath, name, watch->journal);
        if (diffResult == -1)
            return -1;
        if (diffResult == 1)
            return 0;
    }

    if (unlinkat(pendingFd, name, 0) == -1) {
        perror(name);
        return -1;
    }
    return 0;
}

static int writeCreatedFile(FILE *journal, int pendingFd, const char *name)
{
    int fd = openat(pendingFd, name, O_RDONLY | O_CLOEXEC);
    if (fd == -1) {
        perror(name);
        return -1;
    }

    FILE *source = fdopen(fd, "r");
    if (source == NULL) {
        perror("fdopen");
        close(fd);
        return -1;
    }

    struct stat info;
    int result = -1;
    if (fstat(fd, &info) == 0 &&
        fprintf(journal, "CREATE %zu %jd\n%s\n",
                strlen(name), (intmax_t)info.st_size, name) >= 0) {
        char buffer[BUFSIZ];
        size_t count;
        while ((count = fread(buffer, 1, sizeof(buffer), source)) > 0) {
            if (fwrite(buffer, 1, count, journal) != count)
                break;
        }
        if (count == 0 && !ferror(source) && fputc('\n', journal) != EOF)
            result = 0;
    }

    if (result == -1)
        perror(name);
    fclose(source);
    return result;
}

static int recordDeletedFiles(const CwdWatch *watch, int pendingFd)
{
    DIR *working = opendir(watch->workingPath);
    if (working == NULL) {
        perror(watch->workingPath);
        return -1;
    }

    int cwdFd = dirfd(watch->directory);
    int result = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(working);
        if (entry == NULL) {
            if (errno != 0) {
                perror("readdir working copy");
                result = -1;
            }
            break;
        }

        const char *name = entry->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
            continue;

        struct stat info;
        if (fstatat(cwdFd, name, &info, AT_SYMLINK_NOFOLLOW) == 0)
            continue;
        if (errno != ENOENT) {
            perror(name);
            result = -1;
            break;
        }

        if (mkdirat(pendingFd, name, 0700) == -1) {
            if (errno == EEXIST)
                continue;
            perror(name);
            result = -1;
            break;
        }
        if (fprintf(watch->journal, "DELETE %zu\n%s\n", strlen(name), name) < 0) {
            perror("journal");
            result = -1;
            break;
        }
    }

    closedir(working);
    return result;
}

static int finishPendingCopies(DIR *pending, int workingFd)
{
    int pendingFd = dirfd(pending);
    rewinddir(pending);

    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(pending);

        if (entry == NULL) {
            if (errno == 0)
                return 0;

            perror("readdir pending copies");
            return -1;
        }

        const char *name = entry->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
            continue;

        struct stat info;
        if (fstatat(pendingFd, name, &info, AT_SYMLINK_NOFOLLOW) == -1) {
            perror(name);
            return -1;
        }

        int result;
        if (S_ISDIR(info.st_mode)) {
            if (workingFd >= 0 && unlinkat(workingFd, name, 0) == -1) {
                perror(name);
                return -1;
            }
            result = unlinkat(pendingFd, name, AT_REMOVEDIR);
        } else {
            result = workingFd >= 0 ? renameat(pendingFd, name, workingFd, name)
                                    : unlinkat(pendingFd, name, 0);
        }
        if (result == -1) {
            perror(name);
            return -1;
        }
    }
}

static int printFileDiff(int cwdFd, const char *oldPath, const char *name, FILE *destination)
{
    char currentPath[NAME_MAX + sizeof("./")];
    snprintf(currentPath, sizeof(currentPath), "./%s", name);
    char *const argv[] = {"diff", "-u", "--", (char *)oldPath, currentPath, NULL};

    int outputFd;
    pid_t pid = spawnCommandWithStdout(cwdFd, argv, &outputFd);
    if (pid < 0)
        return -1;

    int result = 0;
    FILE *output = fdopen(outputFd, "r");

    if (output != NULL) {
        char line[DIFF_LINE_CAPACITY];

        while (fgets(line, sizeof(line), output) != NULL) {
            if (fputs(line, destination) == EOF) {
                perror("journal");
                result = -1;
                break;
            }
        }

        if (ferror(output)) {
            perror("read diff output");
            result = -1;
        }

        fclose(output);
    } else {
        perror("fdopen");
        close(outputFd);
        result = -1;
    }

    int status;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);

    if (waited == -1) {
        perror("waitpid");
        return -1;
    }
    if (result == -1 || !WIFEXITED(status) || WEXITSTATUS(status) > 1)
        return -1;
    return WEXITSTATUS(status);
}
