#ifndef SRC_COMMON_H
#define SRC_COMMON_H

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BASELINE_DIR_NAME   "baseline"
#define CURRENT_DIR_NAME    "current"
#define PATCHES_DIR_NAME    "patches"
#define PROC_STAT_COPY_NAME "proc_info.stat"
#define STAGE_DIR_NAME      "stage_tmp"
#define RETIRED_DIR_NAME    "retired_tmp"
#define CMD_PIPE_NAME       "cmd.fifo"
#define DAEMON_LOG_NAME     "daemon.log"

#define DEFAULT_INTERVAL_MS 1000L
#define MIN_INTERVAL_MS     50L

#endif /* SRC_COMMON_H */