#ifndef COMMON_H
#define COMMON_H

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/wait.h>

#define CHECK(cond, msg) do { \
    if (cond) { \
        perror(msg); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

void run_consumer(int shm_id, pid_t parent_pid);
void notify_and_wait(pid_t target_pid, int send_sig, int wait_sig);

#endif // COMMON_H

