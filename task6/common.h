#ifndef COMMON_H
#define COMMON_H

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/select.h>

#define FIFO_CMD   "/tmp/proc_mon_cmd.fifo"
#define FIFO_RESP  "/tmp/proc_mon_resp.fifo"
#define MAX_LINE   512
#define RESP_BUF   65536

#endif 
