#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BUF_SIZE 4096

int CopyFile(const char* src, const char* dst)
{
    int in = open(src, O_RDONLY);
    if (in < 0)
        return -1;

    MakeParentDirs(dst);
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) {
        close(in);
        return -1;
    }

    char buf[BUF_SIZE];
    ssize_t n;
    int result = 0;
    while ((n = read(in, buf, sizeof(buf))) > 0) {
        if (write(out, buf, n) != n) {
            result = -1;
            break;
        }
    }
    if (n < 0)
        result = -1;

    close(in);
    close(out);
    return result;
}

int MakeParentDirs(const char* path)
{
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);

    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) < 0 && errno != EEXIST)
                return -1;
            *p = '/';
        }
    }
    return 0;
}

int FileExists(const char* path)
{
    return access(path, F_OK) == 0;
}

int RunCommand(char* const argv[], const char* out_path)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;

    if (pid == 0) {
        int fd = open(out_path ? out_path : "/dev/null", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        int null_fd = open("/dev/null", O_RDWR);
        if (fd >= 0)
            dup2(fd, STDOUT_FILENO);
        if (null_fd >= 0) {
            dup2(null_fd, STDIN_FILENO);
            dup2(null_fd, STDERR_FILENO);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int IsTextFile(const char* path)
{
    int fds[2];
    if (pipe(fds) < 0)
        return 0;

    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return 0;
    }

    if (pid == 0) {
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[1]);
        execlp("file", "file", "-b", "--mime-type", path, (char*)NULL);
        _exit(127);
    }

    close(fds[1]);
    char buf[128] = {0};
    ssize_t total = 0, n;
    while (total < (ssize_t)sizeof(buf) - 1 &&
           (n = read(fds[0], buf + total, sizeof(buf) - 1 - total)) > 0)
        total += n;
    close(fds[0]);
    waitpid(pid, NULL, 0);

    return strncmp(buf, "text/", 5) == 0;
}

long long MtimeNs(const struct stat* st)
{
#ifdef __APPLE__
    return st->st_mtimespec.tv_sec * 1000000000LL + st->st_mtimespec.tv_nsec;
#else
    return st->st_mtim.tv_sec * 1000000000LL + st->st_mtim.tv_nsec;
#endif
}

void TimeString(char* buf, int size)
{
    time_t now = time(NULL);
    strftime(buf, size, "%Y-%m-%d %H:%M:%S", localtime(&now));
}
