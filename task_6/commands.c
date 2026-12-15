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
static void print_file(const char* name)
{
    FILE* f = fopen(name, "r");
    if (!f) { perror(name); return; }
    char buf[4096];
    while (fgets(buf, sizeof(buf), f)) fputs(buf, stdout);
    fclose(f);
}

static void history(long count, long ago)
{
    for (long n = number - ago; n > 0 && count > 0; n--, count--) {
        char name[64];
        printf("Sample %ld: ", n);
        snprintf(name, sizeof(name), "%06ld.time", n); print_file(name);
        snprintf(name, sizeof(name), "%06ld.diff", n); print_file(name);
    }
}

void command(char* line)
{
    char* cmd = strtok(line, " \t\r\n");
    if (!cmd) return;
    char* arg = strtok(NULL, " \t\r\n");
    char* extra = strtok(NULL, " \t\r\n");
    long n = arg ? parse(arg) : -1;
    if (!strcmp(cmd, "stop") && !arg) running = 0;
    else if (!strcmp(cmd, "diff") && !arg) history(1, 0);
    else if (!strcmp(cmd, "history") && n > 0 && (!extra || !strcmp(extra,"0") || parse(extra)>0) && !strtok(NULL," \t\r\n")) history(n, extra && strcmp(extra,"0") ? parse(extra) : 0);
    else if (!strcmp(cmd, "period") && n > 0 && !extra) period = n;
    else if (!strcmp(cmd, "pid") && n > 0 && !extra) {
        if (snapshot(n, "check") == 0) { unlink("check"); pid = n; }
    } else puts("Commands: diff | history K [AGO] | period MS | pid PID | stop");
}

