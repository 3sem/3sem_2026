#ifndef IPC_COMMON_H
#define IPC_COMMON_H

#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>


#define DIE(msg)                                                               \
    do {                                                                       \
        fprintf(stderr, "[ERROR] %s:%d (%s): %s\n", __FILE__, __LINE__, msg,   \
                strerror(errno));                                              \
        exit(EXIT_FAILURE);                                                    \
    } while (0)

#endif /* IPC_COMMON_H */