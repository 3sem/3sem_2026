#include "common_defs.h"

static volatile sig_atomic_t running = 1;   // флаг «живём»; пишется из signal_handler
static MonitorState *g_state = NULL;        // чтобы handler мог логировать
static int fifo_fd = -1;                    // дескриптор FIFO (только в -d)

/* ================= signals / daemon ================= */

// SIGTERM/SIGINT -> ставим running=0, цикл while(running) выходит
void signal_handler(int sig)
{
    (void)sig;
    running = 0;
    if (g_state)
        fprintf(stderr, "Received signal, shutting down\n");
}

/* п.8: короткая версия.
   fork: родитель умирает, ребёнок продолжает.
   setsid -> новая сессия (отвязка от терминала).
   chdir("/") -> не держим CWD.
   close(0/1/2) -> отвязка stdio.
   SIGHUP/SIGPIPE игнор, SIGTERM/SIGINT -> handler. */
void daemonize(void)
{
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); exit(1); }
    if (pid > 0)  exit(0);

    setsid();
    chdir("/");
    close(STDIN_FILENO);
    close(STDOUT_FILENO);
    close(STDERR_FILENO);

    signal(SIGHUP,  SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, signal_handler);
    signal(SIGINT,  signal_handler);
}

/* ================= /proc ================= */

/* readlink /proc/<pid>/cwd -> путь. NULL, если процесса нет/cwd не читается */
char* get_process_cwd(pid_t pid)
{
    static char cwd_path[MAX_PATH_LEN];
    char proc_path[256];
    snprintf(proc_path, sizeof(proc_path), "/proc/%d/cwd", pid);

    ssize_t len = readlink(proc_path, cwd_path, sizeof(cwd_path) - 1);
    if (len < 0) {
        perror("readlink /proc/PID/cwd");
        return NULL;
    }
    cwd_path[len] = '\0';
    return cwd_path;
}

/* ================= state ================= */

/* заполняем MonitorState начальными значениями.
   monitored_dir = strdup(cwd) — освобождается в cleanup_monitor_state. */
int init_monitor_state(MonitorState *state, pid_t pid)
{
    state->monitored_pid     = pid;
    state->sample_period_ms  = DEFAULT_SAMPLE_PERIOD_MS;
    state->current_sample    = 0;
    state->first_backup_done = false;
    state->file_count        = 0;

    char *cwd = get_process_cwd(pid);
    if (cwd == NULL) return -1;

    state->monitored_dir = strdup(cwd);
    if (state->monitored_dir == NULL) { perror("strdup"); return -1; }

    fprintf(stderr, "[init] PID=%d, dir=%s\n", pid, cwd);
    return 0;
}

void cleanup_monitor_state(MonitorState *state)
{
    if (state->monitored_dir) {
        free(state->monitored_dir);
        state->monitored_dir = NULL;
    }
}

/* ================= IPC ================= */

/* mkfifo если нет + open(O_RDONLY|O_NONBLOCK).
   stat() перед mkfifo — чтобы пережить остаток FIFO после SIGKILL. */
int init_ipc(void)
{
    struct stat st;
    if (stat(FIFO_PATH, &st) != 0) {
        if (mkfifo(FIFO_PATH, 0666) != 0) {
            perror("mkfifo");
            return -1;
        }
    }
    fifo_fd = open(FIFO_PATH, O_RDONLY | O_NONBLOCK);
    if (fifo_fd < 0) { perror("open fifo"); return -1; }
    fprintf(stderr, "[ipc] FIFO ready: %s\n", FIFO_PATH);
    return 0;
}

// close + unlink FIFO (при штатном завершении)
void cleanup_ipc(void)
{
    if (fifo_fd >= 0) { close(fifo_fd); fifo_fd = -1; }
    unlink(FIFO_PATH);
}

/*
 * Команды (4 штуки, с restore как в исходнике):
 *   <N>                   -> откат всей директории на семпл N
 *   show <N>              -> показать диффы семпла N
 *   restore <file> <N>    -> восстановить конкретный файл на семпл N
 *                            (создаёт <file>_restored_<N> / restored_<hash>_<N>)
 *   exit                  -> выход
 */
int read_and_dispatch(MonitorState *state)
{
    if (fifo_fd < 0) return 0;

    char buf[MAX_CMD_LEN] = "";
    ssize_t n = read(fifo_fd, buf, sizeof(buf) - 1);
    if (n <= 0) {
        if (n < 0 && errno == EAGAIN) return 0;   // пусто — не страшно
        return 0;
    }
    buf[n] = '\0';

    // обрезаем хвостовые \n \r пробелы
    size_t l = strlen(buf);
    while (l > 0 && (buf[l-1] == '\n' || buf[l-1] == '\r' || buf[l-1] == ' '))
        buf[--l] = '\0';
    if (l == 0) return 0;

    if (strcmp(buf, "exit") == 0) {
        running = 0;
        return -1;
    }

    /* restore <file> <N> */
    char fname[MAX_PATH_LEN] = "";
    int  sample = 0;
    if (sscanf(buf, "restore %4095s %d", fname, &sample) == 2) {
        if (restore_file_to_sample(state, fname, sample) == 0)
            fprintf(stderr, "[restore] %s -> sample %d OK\n", fname, sample);
        else
            fprintf(stderr, "[restore] %s -> sample %d FAILED\n", fname, sample);
        return 1;
    }

    /* show <N> */
    int val = 0;
    if (sscanf(buf, "show %d", &val) == 1) {
        char out[MAX_RESPONSE_LEN];
        if (show_sample(state, val, out, sizeof(out)) == 0)
            fprintf(stderr, "%s", out);
        else
            fprintf(stderr, "[show %d] no diffs for sample %d\n", val, val);
        return 1;
    }

    /* <N> */
    if (sscanf(buf, "%d", &val) == 1) {
        /* откат всей директории: переиспользуем restore_file_to_sample
         * для каждого файла, но это дорого; проще — обойти state->files[].
         * Здесь оставляем только показ/одиночный restore; для массового
         * отката используем цикл по state->files[]. */
        if (val < 0 || val > state->current_sample) {
            fprintf(stderr, "[N] invalid sample %d (current %d)\n",
                    val, state->current_sample);
            return 1;
        }
        int ok = 0, fail = 0;
        for (size_t j = 0; j < state->file_count; j++) {
            if (restore_file_to_sample(state, state->files[j].path, val) == 0)
                ok++;
            else
                fail++;
        }
        fprintf(stderr, "[N=%d] restored %d, failed %d\n", val, ok, fail);
        return 1;
    }

    fprintf(stderr, "[ipc] unknown command: %s\n", buf);
    return 1;
}

/* ================= main loops ================= */

/* -d: init_ipc, full backup, цикл:
   read_and_dispatch (команды из FIFO) + sample++ + incremental + nanosleep */
int run_daemon(MonitorState *state)
{
    g_state = state;

    if (init_ipc() != 0) return -1;
    if (create_full_backup(state) != 0)
        fprintf(stderr, "[warn] initial full backup failed\n");

    fprintf(stderr, "[daemon] started, pid=%d, dir=%s\n",
            state->monitored_pid, state->monitored_dir);

    struct timespec sleep_time;
    sleep_time.tv_sec  = state->sample_period_ms / 1000;
    sleep_time.tv_nsec = (state->sample_period_ms % 1000) * 1000000L;

    while (running) {
        read_and_dispatch(state);

        state->current_sample++;
        int changed = create_incremental_backup(state);
        if (changed > 0)
            fprintf(stderr, "[sample %d] %d file(s) changed\n",
                    state->current_sample, changed);

        nanosleep(&sleep_time, NULL);
    }

    cleanup_ipc();
    g_state = NULL;
    fprintf(stderr, "[daemon] stopped\n");
    return 0;
}

/* -i / без флага: полный бекап, потом цикл select(stdin, timeout).
   timeout = sample_period_ms -> если тишина, авто-семпл.
   иначе читаем строку: quit/status/sample/restore/show/<N>. */
int run_interactive(MonitorState *state)
{
    fprintf(stderr, "[interactive] PID=%d, dir=%s\n",
            state->monitored_pid, state->monitored_dir);

    if (create_full_backup(state) != 0)
        fprintf(stderr, "[warn] initial full backup failed\n");

    printf(
        "Interactive mode. Commands:\n"
        "  <N>                   - roll back directory to sample N\n"
        "  show <N>              - print diffs of sample N\n"
        "  restore <file> <N>    - restore one file to sample N\n"
        "  sample                - take a sample now\n"
        "  status                - show state\n"
        "  quit                  - exit\n"
        "\nPress Enter to take a sample, or type a command:\n");

    char input[MAX_CMD_LEN];
    struct timespec sleep_time;
    sleep_time.tv_sec  = state->sample_period_ms / 1000;
    sleep_time.tv_nsec = (state->sample_period_ms % 1000) * 1000000L;

    while (running) {
        // select с таймаутом: ждём stdin, но не дольше sample_period_ms
        fd_set rfds;
        struct timeval tv;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        tv.tv_sec  = sleep_time.tv_sec;
        tv.tv_usec = sleep_time.tv_nsec / 1000;

        int ret = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);

        if (ret > 0 && FD_ISSET(STDIN_FILENO, &rfds)) {
            // есть ввод — читаем строку
            if (fgets(input, sizeof(input), stdin) == NULL) break;

            size_t l = strlen(input);
            while (l > 0 && (input[l-1] == '\n' || input[l-1] == '\r'))
                input[--l] = '\0';

            if (strcmp(input, "quit") == 0 || strcmp(input, "exit") == 0) break;

            if (strcmp(input, "status") == 0) {
                printf("PID: %d\nDir: %s\nSample: %d\nTracked: %zu\nPeriod: %d ms\n",
                       state->monitored_pid, state->monitored_dir,
                       state->current_sample, state->file_count,
                       state->sample_period_ms);
                continue;
            }
            if (strcmp(input, "sample") == 0 || l == 0) {
                // "sample" или просто Enter — ручной семпл
                state->current_sample++;
                int changed = create_incremental_backup(state);
                printf("[sample %d] %d file(s) changed\n",
                       state->current_sample, changed);
                continue;
            }

            char fname[MAX_PATH_LEN] = "";
            int  sample = 0;
            if (sscanf(input, "restore %4095s %d", fname, &sample) == 2) {
                if (restore_file_to_sample(state, fname, sample) == 0)
                    printf("[restore] %s -> sample %d OK\n", fname, sample);
                else
                    printf("[restore] %s -> sample %d FAILED\n", fname, sample);
                continue;
            }

            int val = 0;
            if (sscanf(input, "show %d", &val) == 1) {
                char out[MAX_RESPONSE_LEN];
                if (show_sample(state, val, out, sizeof(out)) == 0)
                    printf("%s", out);
                else
                    printf("[show %d] no diffs for sample %d\n", val, val);
                continue;
            }
            if (sscanf(input, "%d", &val) == 1) {
                // <N> — откат всей директории на N
                if (val < 0 || val > state->current_sample) {
                    printf("[N] invalid sample %d (current %d)\n",
                           val, state->current_sample);
                } else {
                    int ok = 0, fail = 0;
                    for (size_t j = 0; j < state->file_count; j++) {
                        if (restore_file_to_sample(state, state->files[j].path, val) == 0)
                            ok++;
                        else
                            fail++;
                    }
                    printf("[N=%d] restored %d, failed %d\n", val, ok, fail);
                }
                continue;
            }
            printf("Unknown command: %s\n", input);
        } else if (ret == 0) {
            // таймаут: авто-семпл (то же, что Enter)
            state->current_sample++;
            int changed = create_incremental_backup(state);
            if (changed > 0)
                printf("[sample %d] %d file(s) changed\n",
                       state->current_sample, changed);
        }
    }

    fprintf(stderr, "[interactive] stopped\n");
    return 0;
}