#include "daemon_ipc.h"
#include "maps_diff.h"

static volatile sig_atomic_t keep_running = 1;

static void sig_handler(int sig) {
    (void)sig;
    keep_running = 0;
}

void daemonize_process(void) {
    pid_t pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);

    if (setsid() < 0) exit(EXIT_FAILURE);

    signal(SIGHUP, SIG_IGN);
    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);

    umask(0);
    if (chdir("/") < 0) exit(EXIT_FAILURE);

    int devnull = open("/dev/null", O_RDWR);
    if (devnull != -1) {
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDOUT_FILENO);
        dup2(devnull, STDERR_FILENO);
        if (devnull > 2) close(devnull);
    }
}

static void send_reply(const char *msg) {
    int fd = open(FIFO_RESP, O_WRONLY | O_NONBLOCK);
    if (fd != -1) {
        ssize_t res = write(fd, msg, strlen(msg));
        (void)res;
        close(fd);
    }
}

static void handle_command(char *cmd, pid_t *target_pid, int *period_ms) {
    cmd[strcspn(cmd, "\r\n")] = 0;
    char *resp = calloc(1, RESP_BUF);
    if (!resp) return;

    if (strncmp(cmd, "PERIOD ", 7) == 0) {
        int val = atoi(cmd + 7);
        if (val >= 10) {
            *period_ms = val;
            snprintf(resp, RESP_BUF, "[OK] Период семплирования: %d мс\n", *period_ms);
        } else {
            snprintf(resp, RESP_BUF, "[ERR] Минимальный период: 10 мс\n");
        }
    } else if (strncmp(cmd, "PID ", 4) == 0) {
        pid_t npid = atoi(cmd + 4);
        if (npid > 0 && kill(npid, 0) == 0) {
            *target_pid = npid;
            history_reset_baseline();
            history_take_sample(*target_pid);
            snprintf(resp, RESP_BUF, "[OK] Отслеживается новый PID: %d\n", *target_pid);
        } else {
            snprintf(resp, RESP_BUF, "[ERR] Процесс %d недоступен\n", npid);
        }
    } else if (strcmp(cmd, "LAST") == 0) {
        history_get_last(resp, RESP_BUF);
    } else if (strncmp(cmd, "HIST ", 5) == 0) {
        history_get_k_back(atoi(cmd + 5), resp, RESP_BUF);
    } else if (strncmp(cmd, "PLAY ", 5) == 0) {
        history_play(atoi(cmd + 5), 0, resp, RESP_BUF);
    } else if (strncmp(cmd, "RPLAY ", 6) == 0) {
        history_play(atoi(cmd + 6), 1, resp, RESP_BUF);
    } else if (strncmp(cmd, "RESTORE ", 8) == 0) {
        history_restore_step(atoi(cmd + 8), resp, RESP_BUF);
    } else if (strcmp(cmd, "STOP") == 0) {
        snprintf(resp, RESP_BUF, "[OK] Демон остановлен.\n");
        keep_running = 0;
    } else {
        snprintf(resp, RESP_BUF,
                 "Команды управления:\n"
                 "  PERIOD <ms>   - изменить период опроса T\n"
                 "  PID <pid>     - переключиться на другой PID\n"
                 "  LAST          - вывести текущий (последний) diff\n"
                 "  HIST <k>      - вывести k последних diff-ов\n"
                 "  PLAY <k>      - визуализация k шагов вперёд\n"
                 "  RPLAY <k>     - визуализация k шагов назад (обратный diff)\n"
                 "  RESTORE <id>  - восстановить полный maps на шаг id\n"
                 "  STOP          - завершить работу демона\n");
    }

    send_reply(resp);
    free(resp);
}

void run_monitor_loop(pid_t initial_pid, int initial_period_ms, int interactive) {
    struct sigaction sa = {0};
    sa.sa_handler = sig_handler;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    unlink(FIFO_CMD);
    unlink(FIFO_RESP);
    mkfifo(FIFO_CMD, 0666);
    mkfifo(FIFO_RESP, 0666);

    int cmd_fd = open(FIFO_CMD, O_RDWR | O_NONBLOCK);
    if (cmd_fd == -1) return;

    pid_t target_pid = initial_pid;
    int period_ms = initial_period_ms;

    history_init();
    history_take_sample(target_pid);

    if (interactive) {
        printf("[INTERACTIVE] Мониторинг PID=%d, период T=%d мс. Команды через %s\n",
               target_pid, period_ms, FIFO_CMD);
    }

    while (keep_running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(cmd_fd, &rfds);

        struct timeval tv;
        tv.tv_sec = period_ms / 1000;
        tv.tv_usec = (period_ms % 1000) * 1000;

        int ret = select(cmd_fd + 1, &rfds, NULL, NULL, &tv);
        if (ret > 0 && FD_ISSET(cmd_fd, &rfds)) {
            char buf[256];
            ssize_t n = read(cmd_fd, buf, sizeof(buf) - 1);
            if (n > 0) {
                buf[n] = '\0';
                handle_command(buf, &target_pid, &period_ms);
            }
        } else if (ret == 0) {
            history_take_sample(target_pid);
        }
    }

    close(cmd_fd);
    history_cleanup();
    unlink(FIFO_CMD);
    unlink(FIFO_RESP);
}
