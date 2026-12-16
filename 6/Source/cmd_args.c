#include "cmd_args.h"

#include <ctype.h>

static int is_num(const char *str);

cmd_args_t check_args(int argc, const char **argv){
    char cmd[256];

    cmd_args_t cmd_args = {
        .pid = getpid(),
        .mode = normal_mod,
    };

    for (int argi = 1; argi < argc; argi++){
        if (!strcmp(argv[argi], "-d")){
            cmd_args.mode = daemon_mod;
        }
        else if (!strcmp(argv[argi], "-i")){
            cmd_args.mode = normal_mod;
        }
        else if (is_num(argv[argi])) {
            cmd_args.pid = (pid_t)strtol(argv[argi], NULL, 10);
        }
        else {
            fprintf(stderr, "unknown flag : \"%s\"", argv[argi]);
        }
    }

    snprintf(cmd, sizeof(cmd), "/proc/%d/cwd", cmd_args.pid);
    ssize_t len = readlink(cmd, cmd_args.path, PATH_MAX - 1);
    cmd_args.path[len] = '\0';

    return cmd_args;
}

static int is_num(const char *str){
    for (; *str != '\0'; str++){
        if (!isdigit(*str)) return 0;
    }

    return 1;
}