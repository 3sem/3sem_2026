#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <poll.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "monitor.h"
int snapshot(long target, const char* name)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/%ld/maps", target);
    FILE* in = fopen(path, "r");
    if (!in) { perror(path); return -1; }
    FILE* out = fopen(name, "w");
    if (!out) { perror(name); fclose(in); return -1; }
    char* line = NULL;
    size_t cap = 0;
    int result = 0;
    while (getline(&line, &cap, in) != -1) {
        if (fputs(line, out) == EOF) { result = -1; break; }
    }
    if (ferror(in)) result = -1;
    free(line);
    fclose(in);
    if (fclose(out) == EOF) result = -1;
    if (result) unlink(name);
    return result;
}

int sample(void)
{
    if (snapshot(pid, "next") == -1) return -1;
    char name[64], stamp[64];
    snprintf(name, sizeof(name), "%06ld.diff", number + 1);
    snprintf(stamp, sizeof(stamp), "%06ld.time", number + 1);
    int fd = open(name, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd == -1) { unlink("next"); return -1; }
    pid_t child = fork();
    if (child == 0) {
        if (dup2(fd, STDOUT_FILENO) == -1) _exit(2);
        close(fd);
        execlp("diff", "diff", "-u", "--label", "maps", "--label", "maps", "previous", "next", (char*)NULL);
        _exit(2);
    }
    close(fd);
    int status = 0;
    pid_t waited = -1;
    if (child > 0) do { waited = waitpid(child, &status, 0); } while (waited == -1 && errno == EINTR);
    if (waited != child || child < 0 || !WIFEXITED(status) || WEXITSTATUS(status) > 1) goto fail;
    FILE* f = fopen(stamp, "w");
    if (!f) goto fail;
    struct timespec now;
    int ok = clock_gettime(CLOCK_REALTIME, &now) == 0;
    if (ok) ok = fprintf(f, "%lld.%03ld PID %ld\n", (long long)now.tv_sec, now.tv_nsec / 1000000, pid) > 0;
    if (fclose(f) == EOF) ok = 0;
    if (!ok || rename("next", "previous") == -1) goto fail;
    number++;
    return 0;
fail:
    unlink(name); unlink(stamp); unlink("next");
    return -1;
}

