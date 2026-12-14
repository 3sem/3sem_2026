#include "watch_engine.h"

static bool build_absolute_path(char *out, size_t cap, const char *input) {
    if (input[0] == '/') {
        int n = snprintf(out, cap, "%s", input);
        return (n > 0 && (size_t)n < cap);
    }
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        return false;
    }
    size_t clen = strlen(cwd);
    while (clen > 1 && cwd[clen - 1] == '/') {
        cwd[--clen] = '\0';
    }
    int n = snprintf(out, cap, "%s/%s", cwd, input);
    return (n > 0 && (size_t)n < cap);
}

static bool paths_overlap(const char *a, const char *b) {
    size_t la = strlen(a);
    size_t lb = strlen(b);
    while (la > 1 && a[la - 1] == '/') la--;
    while (lb > 1 && b[lb - 1] == '/') lb--;

    if (la <= lb && strncmp(a, b, la) == 0 &&
        (b[la] == '\0' || b[la] == '/')) {
        return true;
    }
    if (lb <= la && strncmp(b, a, lb) == 0 &&
        (a[lb] == '\0' || a[lb] == '/')) {
        return true;
    }
    return false;
}

int main(int argc, char *argv[]) {
    bool daemon_flag = false;
    int idx = 1;

    if (argc > idx && strcmp(argv[idx], "-i") == 0) {
        daemon_flag = false;
        idx++;
    } else if (argc > idx && strcmp(argv[idx], "-d") == 0) {
        daemon_flag = true;
        idx++;
    }

    if (argc - idx != 2) {
        fprintf(stderr, "Usage: %s [-i|-d] <pid> <backup_dir>\n", argv[0]);
        return EXIT_FAILURE;
    }

    pid_t pid = (pid_t)strtol(argv[idx], NULL, 10);
    const char *raw_backup = argv[idx + 1];

    if (pid <= 0) {
        fprintf(stderr, "Invalid PID\n");
        return EXIT_FAILURE;
    }

    char abs_backup[PATH_MAX];
    if (!build_absolute_path(abs_backup, sizeof(abs_backup), raw_backup)) {
        fprintf(stderr, "Backup path is too long or invalid\n");
        return EXIT_FAILURE;
    }

    struct stat st_existing;
    if (stat(abs_backup, &st_existing) == 0) {
        fprintf(stderr, "Backup directory already exists: %s\n", abs_backup);
        return EXIT_FAILURE;
    }

    char proc_cwd[PATH_MAX];
    if (!resolve_proc_cwd(pid, proc_cwd, sizeof(proc_cwd))) {
        fprintf(stderr, "Cannot read /proc/%d/cwd\n", (int)pid);
        return EXIT_FAILURE;
    }

    if (paths_overlap(abs_backup, proc_cwd)) {
        fprintf(stderr, "Backup directory must be outside monitored cwd (%s)\n",
                proc_cwd);
        return EXIT_FAILURE;
    }

    WatchContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.target_pid = pid;
    ctx.interval_ms = DEFAULT_INTERVAL_MS;
    ctx.daemon_mode = daemon_flag;
    ctx.keep_running = 1;
    ctx.fifo_read_fd = -1;
    ctx.fifo_dummy_write_fd = -1;
    ctx.out_stream = stdout;
    snprintf(ctx.backup_root, sizeof(ctx.backup_root), "%s", abs_backup);

    if (!setup_signal_handlers()) {
        fprintf(stderr, "Failed to install signal handlers\n");
        return EXIT_FAILURE;
    }

    if (!prepare_backup_layout(&ctx)) {
        fprintf(stderr, "Failed to initialize backup layout\n");
        return EXIT_FAILURE;
    }

    if (!open_command_fifo(&ctx)) {
        fprintf(stderr, "Failed to create FIFO %s\n", ctx.fifo_path);
        return EXIT_FAILURE;
    }

    if (ctx.daemon_mode) {
        if (!become_background_daemon(&ctx)) {
            close_command_fifo(&ctx);
            fprintf(stderr, "Failed to enter daemon mode\n");
            return EXIT_FAILURE;
        }
    }

    int rc = run_watch_loop(&ctx);

    close_command_fifo(&ctx);
    free_manifest(&ctx.last_manifest);
    return (rc == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}