#include "monitor.h"

#include "common/linuxCmd.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { PROC_PATH_CAPACITY      = 64,
       ENCODING_NAME_CAPACITY  = 32,
       DIFF_LINE_CAPACITY      = 4096 };
static const unsigned int SAMPLE_INTERVAL_SECONDS = 1;

typedef struct {
    pid_t targetPid;
    DIR *directory;
    char path[PATH_MAX];
    char backupPath[PATH_MAX];
} CwdWatch;

typedef struct {
    size_t regularFileCount;
    size_t textFileCount;
} CwdSample;

static void closeCwd(CwdWatch *watch);
static int bindCwd(CwdWatch *watch, pid_t targetPid);
static int saveInitialCopy(CwdWatch *watch, char *backupPath);
static int copyBackupFile(int cwdFd, int backupFd, const char *name);
static int monitorCwd(CwdWatch *watch);
static void printFileDiff(int cwdFd, const char *oldPath, const char *name);

static int isRegularTextFile(int cwdFd, const char* fileName);

int runMonitor(void *context)
{
    const pid_t *targetPid = context;
    CwdWatch watch = {0};
    if (bindCwd(&watch, *targetPid) == -1)
        return -1;

    char backupPath[] = "backup-XXXXXX";
    int result = saveInitialCopy(&watch, backupPath);
    if (result == 0){
        if (realpath(backupPath, watch.backupPath) == NULL) {
            perror(backupPath);
            closeCwd(&watch);
            return -1;
        }

        result = monitorCwd(&watch);
    }
    
    closeCwd(&watch);
    return result;
}

static void closeCwd(CwdWatch *watch)
{
    if (watch->directory != NULL && closedir(watch->directory) == -1)
        perror("closedir");

    watch->directory = NULL;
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

static int readCwdSample(CwdWatch *watch, CwdSample *sample, int backupFd)
{
    int cwdFd = dirfd(watch->directory);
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
        if (S_ISREG(info.st_mode)){
            ++sample->regularFileCount;
            if(isRegularTextFile(cwdFd, entry->d_name)){
                ++sample->textFileCount;
                if (backupFd >= 0) {
                    if (copyBackupFile(cwdFd, backupFd, entry->d_name) == -1)
                        return -1;
                } else {
                    char oldPath[PATH_MAX];
                    int length = snprintf(oldPath, sizeof(oldPath), "%s/%s",
                                          watch->backupPath, entry->d_name);

                    if (length >= 0 && (size_t)length < sizeof(oldPath) &&
                        access(oldPath, F_OK) == 0) {
                        printFileDiff(cwdFd, oldPath, entry->d_name);
                    }
                }
            }
        }
    }
}

static int monitorCwd(CwdWatch *watch)
{
    for (;;) {
        CwdSample sample;
        if (readCwdSample(watch, &sample, -1) == -1)
            return -1;

        printf("PID %ld | cwd: %s | files: %zu | text files: %zu\n",
               (long)watch->targetPid, watch->path, sample.regularFileCount, sample.textFileCount);
        fflush(stdout);
        sleep(SAMPLE_INTERVAL_SECONDS);
    }
}

static int isRegularTextFile(int cwdFd, const char* fileName){
    static const char* const supportedEncodings[] = {"us-ascii", "utf-8"};
    const size_t encodingCount = sizeof(supportedEncodings) / sizeof(supportedEncodings[0]);

    char *const argv[] = {"file", "-b", "--mime-encoding", "--", (char *)fileName, NULL};
    int outputFd;
    pid_t curPid = spawnCommandWithStdout(cwdFd, argv, &outputFd);
    if (curPid < 0){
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
    int result = readCwdSample(watch, &sample, backupFd);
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

static void printFileDiff(int cwdFd, const char *oldPath, const char *name)
{
    char currentPath[NAME_MAX + sizeof("./")];
    snprintf(currentPath, sizeof(currentPath), "./%s", name);
    char *const argv[] = {"diff", "-u", "--", (char *)oldPath, currentPath, NULL};

    int outputFd;
    pid_t pid = spawnCommandWithStdout(cwdFd, argv, &outputFd);
    if (pid < 0)
        return;

    FILE *output = fdopen(outputFd, "r");
    if (output != NULL) {
        char line[DIFF_LINE_CAPACITY];
        while (fgets(line, sizeof(line), output) != NULL)
            fputs(line, stdout);
        if (ferror(output))
            perror("read diff output");
        fclose(output);
    } else {
        perror("fdopen");
        close(outputFd);
    }

    waitpid(pid, NULL, 0);
}
