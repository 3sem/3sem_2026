#include "util.h"

#include <dirent.h>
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
    int in_fd = open(src, O_RDONLY);
    if (in_fd < 0) {
        return -1;
    }

    MakeParentDirs(dst);
    int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        close(in_fd);
        return -1;
    }

    char buffer[BUF_SIZE];
    ssize_t bytes_read = 0;
    int result = 0;
    while ((bytes_read = read(in_fd, buffer, sizeof(buffer))) > 0) {
        if (write(out_fd, buffer, (size_t)bytes_read) != bytes_read) {
            result = -1;
            break;
        }
    }
    if (bytes_read < 0) {
        result = -1;
    }

    close(in_fd);
    close(out_fd);
    return result;
}

int MakeParentDirs(const char* path)
{
    char tmp[PATH_MAX];
    int written = snprintf(tmp, sizeof(tmp), "%s", path);
    if (written < 0 || (size_t)written >= sizeof(tmp)) {
        return -1;
    }

    for (char* cursor = tmp + 1; *cursor != '\0'; cursor++) {
        if (*cursor == '/') {
            *cursor = '\0';
            if (mkdir(tmp, 0755) < 0 && errno != EEXIST) {
                return -1;
            }
            *cursor = '/';
        }
    }
    return 0;
}

int EnsureDir(const char* dir_path)
{
    if (dir_path == NULL || dir_path[0] == '\0') {
        return -1;
    }

    if (MakeParentDirs(dir_path) < 0) {
        return -1;
    }

    if (mkdir(dir_path, 0755) < 0 && errno != EEXIST) {
        return -1;
    }

    struct stat dir_stat;
    if (stat(dir_path, &dir_stat) < 0) {
        return -1;
    }
    if (!S_ISDIR(dir_stat.st_mode)) {
        return -1;
    }

    return 0;
}

int ClearDir(const char* dir_path)
{
    if (dir_path == NULL || dir_path[0] == '\0' || strcmp(dir_path, "/") == 0) {
        return -1;
    }

    DIR* dir = opendir(dir_path);
    if (dir == NULL) {
        if (errno == ENOENT) {
            return 0;
        }
        return -1;
    }

    int status = 0;
    struct dirent* entry = NULL;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        char child_path[PATH_MAX];
        int written = snprintf(child_path, sizeof(child_path), "%s/%s", dir_path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child_path)) {
            status = -1;
            break;
        }

        struct stat entry_stat;
        if (lstat(child_path, &entry_stat) < 0) {
            status = -1;
            break;
        }

        if (S_ISDIR(entry_stat.st_mode)) {
            if (ClearDir(child_path) < 0 || rmdir(child_path) < 0) {
                status = -1;
                break;
            }
        } else {
            if (unlink(child_path) < 0) {
                status = -1;
                break;
            }
        }
    }

    closedir(dir);
    return status;
}

void RemoveEmptyParents(const char* file_path, const char* stop_dir)
{
    char current_path[PATH_MAX];
    int written = snprintf(current_path, sizeof(current_path), "%s", file_path);
    if (written < 0 || (size_t)written >= sizeof(current_path)) {
        return;
    }

    char clean_stop[PATH_MAX];
    written = snprintf(clean_stop, sizeof(clean_stop), "%s", stop_dir);
    if (written < 0 || (size_t)written >= sizeof(clean_stop)) {
        return;
    }

    size_t stop_len = strlen(clean_stop);
    while (stop_len > 1 && clean_stop[stop_len - 1] == '/') {
        clean_stop[stop_len - 1] = '\0';
        stop_len--;
    }

    while (1) {
        char* last_slash = strrchr(current_path, '/');
        if (last_slash == NULL || last_slash == current_path) {
            break;
        }
        *last_slash = '\0';

        if (strcmp(current_path, clean_stop) == 0) {
            break;
        }
        if (rmdir(current_path) < 0) {
            break;
        }
    }
}

int FileExists(const char* path)
{
    return access(path, F_OK) == 0;
}

int RunCommand(char* const argv[], const char* out_path)
{
    pid_t pid = fork();
    if (pid < 0) {
        return -1;
    }

    if (pid == 0) {
        const char* target_out = "/dev/null";
        if (out_path != NULL) {
            target_out = out_path;
        }

        int out_fd = open(target_out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        int null_fd = open("/dev/null", O_RDWR);
        if (out_fd >= 0) {
            dup2(out_fd, STDOUT_FILENO);
            close(out_fd);
        }
        if (null_fd >= 0) {
            dup2(null_fd, STDIN_FILENO);
            dup2(null_fd, STDERR_FILENO);
            close(null_fd);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

int IsTextFile(const char* path)
{
    int pipe_fds[2];
    if (pipe(pipe_fds) < 0) {
        return 0;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return 0;
    }

    if (pid == 0) {
        close(pipe_fds[0]);
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[1]);
        execlp("file", "file", "-b", "--mime-type", path, (char*)NULL);
        _exit(127);
    }

    close(pipe_fds[1]);
    char buffer[128] = {0};
    ssize_t total = 0;
    ssize_t bytes_read = 0;
    while (total < (ssize_t)sizeof(buffer) - 1 &&
           (bytes_read = read(pipe_fds[0], buffer + total, sizeof(buffer) - 1 - (size_t)total)) > 0) {
        total += bytes_read;
    }
    close(pipe_fds[0]);
    waitpid(pid, NULL, 0);

    return strncmp(buffer, "text/", 5) == 0;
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
    strftime(buf, (size_t)size, "%Y-%m-%d %H:%M:%S", localtime(&now));
}