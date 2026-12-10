#include "common_defs.h"

int main(int argc, char **argv)
{
    pid_t pid = -1;
    int   daemon_mode = 0;
    int   opt;

    while ((opt = getopt(argc, argv, "p:di")) != -1) {
        switch (opt) {
            case 'p': pid = (pid_t)atoi(optarg); break;
            case 'd': daemon_mode = 1;           break;
            case 'i': daemon_mode = 0;           break;
            default:
                fprintf(stderr, "Usage: %s -p <pid> [-d | -i]\n", argv[0]);
                return 1;
        }
    }

    if (pid == -1) {
        fprintf(stderr, "Error: PID is required (-p <pid>)\n");
        fprintf(stderr, "Usage: %s -p <pid> [-d | -i]\n", argv[0]);
        return 1;
    }

    MonitorState *state = calloc(1, sizeof(MonitorState));
    if (state == NULL) { perror("calloc"); return 1; }

    if (init_monitor_state(state, pid) != 0) {
        fprintf(stderr, "Failed to initialize monitor state\n");
        free(state);
        return 1;
    }

    signal(SIGTERM, signal_handler);
    signal(SIGINT,  signal_handler);
    signal(SIGPIPE, SIG_IGN);

    int rc;
    if (daemon_mode) {
        daemonize();
        rc = run_daemon(state);
    } else {
        rc = run_interactive(state);
    }

    if (rc != 0)
        fprintf(stderr, "Program finished with errors\n");

    cleanup_monitor_state(state);
    free(state);
    return 0;
}