#include "monitor.h"

#include "common/linuxCmd.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { PROC_PATH_CAPACITY     = 64,
       ENCODING_NAME_CAPACITY = 32  };
static const unsigned int SAMPLE_INTERVAL_SECONDS = 1;

typedef struct {
    pid_t targetPid;
    DIR *directory;
    char path[PATH_MAX];
} CwdWatch;

typedef struct {
    size_t regularFileCount;
    size_t textFileCount;
} CwdSample;

static void closeCwd(CwdWatch *watch);
static int bindCwd(CwdWatch *watch, pid_t targetPid);
static int monitorCwd(CwdWatch *watch);

static int isRegularTextFile(int cwdFd, const char* fileName);

int runMonitor(void *context)
{
    const pid_t *targetPid = context;
    CwdWatch watch = {0};
    if (bindCwd(&watch, *targetPid) == -1)
        return -1;

    int result = monitorCwd(&watch);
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

static int readCwdSample(CwdWatch *watch, CwdSample *sample)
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
            }
        }
    }
}

static int monitorCwd(CwdWatch *watch)
{
    for (;;) {
        CwdSample sample;
        if (readCwdSample(watch, &sample) == -1)
            return -1;

        printf("PID %ld | cwd: %s | files: %zu | text files: %zu\n",
               (long)watch->targetPid, watch->path, sample.regularFileCount, sample.textFileCount);
        fflush(stdout);
        sleep(SAMPLE_INTERVAL_SECONDS);
    }
}

static int isRegularTextFile(int cwdFd, const char* fileName){
    static const char *const supportedEncodings[] = {"us-ascii", "utf-8"};
    const size_t encodingCount = sizeof(supportedEncodings) / sizeof(supportedEncodings[0]);
    pid_t curPid = 0;

    int pipe[2] = {0}; 
    if(createPipe(pipe)) return -1;

    if(curPid = forkProc()){
        close(pipe[1]);
        
        char encoding[ENCODING_NAME_CAPACITY];
        int isText = 0;
        FILE *stream = fdopen(pipe[0], "r");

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
            close(pipe[0]);
        }

        waitpid(curPid, NULL, 0);
    }
    else if(curPid == 0){
        if (fchdir(cwdFd) == -1) {
            perror("fchdir");
            _exit(126);
        }
        
        close(pipe[0]);
        dup2(pipe[1], STDOUT_FILENO);
        close(pipe[1]);

        execlp("file", "file", "-b", "--mime-encoding", "--",
            fileName, (char *)NULL);

        perror("execlp file");
        _exit(127);
    }


}
