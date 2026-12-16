#include "common_defs.h"


int main(int argc, char **argv)
{
    pid_t pid = -1;         // PID отслеживаемого процесса (заполнится из -p)
    int   daemon_mode = 0;  // 0 = интерактив (по умолч.), 1 = демон (-d)
    int   opt;

    /* getopt: "p:di" — p требует аргумент (PID), d/i — просто флаги.
       ':' после p значит, что -p ждёт значение: -p 12345 */
    while ((opt = getopt(argc, argv, "p:di")) != -1) {
        switch (opt) {
            case 'p': pid = (pid_t)atoi(optarg); break;   // строка -> pid_t
            case 'd': daemon_mode = 1;           break;   // режим демона
            case 'i': daemon_mode = 0;           break;   // интерактив (явно)
            default:
                // неизвестный флаг — печатаем usage и выходим
                fprintf(stderr, "Usage: %s -p <pid> [-d | -i]\n", argv[0]);
                return 1;
        }
    }

    // без -p работать не можем: не знаем, за кем следить
    if (pid == -1) {
        fprintf(stderr, "Error: PID is required (-p <pid>)\n");
        fprintf(stderr, "Usage: %s -p <pid> [-d | -i]\n", argv[0]);
        return 1;
    }

    /* state — вся «память» демона: files[], monitored_dir, sample, period...
    сalloc = malloc + обнуление (важно: file_count=0, current_sample=0 и т.д.) */
    MonitorState *state = calloc(1, sizeof(MonitorState));
    if (state == NULL) { perror("calloc"); return 1; }

    /* init_monitor_state: readlink /proc/<pid>/cwd -> state->monitored_dir.
       Если процесса нет / cwd не читается — init вернёт -1, выходим. */
    if (init_monitor_state(state, pid) != 0) {
        fprintf(stderr, "Failed to initialize monitor state\n");
        free(state);    // не забыть освободить, раз calloc прошёл
        return 1;
    }

    /* signal handlers:
       SIGTERM/SIGINT -> signal_handler (running=0 -> цикл выходит -> cleanup)
       SIGPIPE        -> игнор (иначе write в закрытый FIFO убьёт процесс) */
    signal(SIGTERM, signal_handler);
    signal(SIGINT,  signal_handler);
    signal(SIGPIPE, SIG_IGN);

    int rc;   // код возврата run_* (0 = ок)
    if (daemon_mode) {
        daemonize();                    // fork+setsid+chdir("/")+close stdio+/dev/null
        rc = run_daemon(state);         // режим -d: init_ipc, full backup, цикл c FIFO
    } else {
        rc = run_interactive(state);    // режим -i: full backup, цикл c stdin
    }

    // run_* вернул не 0 — сообщаем (в stderr; в -d он уже в /dev/null)
    if (rc != 0)
        fprintf(stderr, "Program finished with errors\n");

    /* cleanup: освободить monitored_dir (strdup в init_monitor_state).
       files[] — массив в структуре, отдельно free не нужен. */
    cleanup_monitor_state(state);
    free(state);    // сам MonitorState

    return 0;
}