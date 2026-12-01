#define _GNU_SOURCE

#include "monitor.h"
#include "monitor-control.h"

#include "common/linuxCmd.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <inttypes.h>

#include <dirent.h>
#include <fcntl.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
    PROC_PATH_CAPACITY = 64,
    ENCODING_NAME_CAPACITY = 32,
    DIFF_LINE_CAPACITY = 4096,
    DEFAULT_SAMPLE_INTERVAL_MS = 1000,
    INITIAL_SAMPLE_INDEX_CAPACITY = 64
};

static const char PENDING_COPY_TEMPLATE[] = ".backup-pending-XXXXXX";
struct CwdWatch {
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
};

typedef struct {
    size_t regularFileCount;
    size_t textFileCount;
} CwdSample;

static int bindCwd(CwdWatch *watch, pid_t targetPid);
static int startWatch(CwdWatch *watch, pid_t targetPid);
static void closeCwd(CwdWatch *watch);
static int monitorCwd(CwdWatch *watch, MonitorControl *control);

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
    CwdWatch watch = {0};
    MonitorControl control;

    if (openMonitorControl(&control, config->socketPath, DEFAULT_SAMPLE_INTERVAL_MS) == -1)
        return -1;

    int result = startWatch(&watch, config->targetPid);
    if (result == 0)
        result = monitorCwd(&watch, &control);

    closeMonitorControl(&control);
    closeCwd(&watch);
    return result;
}

pid_t cwdWatchPid(const CwdWatch *watch)
{
    return watch->targetPid;
}

int switchCwdWatch(CwdWatch *watch, pid_t targetPid)
{
    CwdWatch next = {0};
    if (startWatch(&next, targetPid) == -1) {
        closeCwd(&next);
        return -1;
    }

    closeCwd(watch);
    *watch = next;
    return 0;
}

CwdJournalRange cwdWatchSampleRange(const CwdWatch *watch, uint32_t sampleCount)
{
    size_t firstSample = watch->sampleCount > sampleCount ? watch->sampleCount - sampleCount : 0;
    return (CwdJournalRange){
        .fd = fileno(watch->journal),
        .start = firstSample > 0 ? watch->sampleEnds[firstSample - 1] : 0,
        .end = watch->sampleCount > 0 ? watch->sampleEnds[watch->sampleCount - 1] : 0
    };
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

static int monitorCwd(CwdWatch *watch, MonitorControl *control)
{
    while (!control->stopping) {
        int64_t now = monitorNowMs();
        if (now == -1)
            break;

        if (pollMonitorControl(control, watch, now) == -1 || control->stopping)
            break;

        now = monitorNowMs();
        if (now == -1)
            break;
        if (now < control->nextSample)
            continue;

        if (saveCwdSample(watch) == -1)
            break;

        control->nextSample = now + control->periodMs;
    }

    return control->stopping ? 0 : -1;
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
