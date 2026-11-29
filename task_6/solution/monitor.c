#include "monitor.h"

#include <stdio.h>
#include <limits.h>
#include <unistd.h>

const size_t MAX_LINK_PATH_LEN = 64;

int runMonitor(void* context){
    const pid_t* targetPid = context;

    char linkPath[MAX_LINK_PATH_LEN];
    snprintf(linkPath, sizeof(linkPath), "/proc/%d/cwd", *targetPid);

    char cwd[PATH_MAX];
    ssize_t length = readlink(linkPath, cwd, sizeof(cwd));
    if (length == -1) {
        perror(linkPath);
        return -1;
    }
    if ((size_t)length == sizeof(cwd)) {
        fprintf(stderr, "Working directory path is too long\n");
        return -1;
    }

    cwd[length] = '\0';
    printf("Monitoring PID %d in %s\n", *targetPid, cwd);
    
    return 0;
}