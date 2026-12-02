#include "common.h"
#include "daemon_ipc.h"

int main(int argc, char *argv[]) {
    int daemon_mode = 0; 
    pid_t pid = 0;
    int period_ms = 500;
    int opt;

    while ((opt = getopt(argc, argv, "dip:t:")) != -1) {
        switch (opt) {
            case 'd': daemon_mode = 1; break;
            case 'i': daemon_mode = 0; break;
            case 'p': pid = atoi(optarg); break;
            case 't': period_ms = atoi(optarg); break;
            default:
                fprintf(stderr, "Использование: %s [-d | -i] -p <PID> [-t <мс>]\n", argv[0]);
                return EXIT_FAILURE;
        }
    }

    if (pid <= 0 || kill(pid, 0) != 0) {
        fprintf(stderr, "Ошибка: укажите существующий PID через -p <PID>\n");
        return EXIT_FAILURE;
    }

    if (daemon_mode) {
        daemonize_process();
    }

    run_monitor_loop(pid, period_ms, !daemon_mode);
    return EXIT_SUCCESS;
}
