#ifndef CMD_ARGS_H_
#define CMD_ARGS_H

#include "monitor.h"

typedef enum {
    daemon_mod,   
    normal_mod,
} run_mode_t;

typedef struct {
    pid_t        pid;
    char         path[PATH_MAX];
    run_mode_t   mode; 
} cmd_args_t;
    
cmd_args_t check_args(int argc, const char **argv);

#endif