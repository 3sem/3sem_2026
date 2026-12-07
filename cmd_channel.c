#include "watch_engine.h"

static bool path_is_inside_or_equal(const char *candidate, const char *base) {
    size_t blen = strlen(base);
    while (blen > 1 && base[blen - 1] == '/') {
        blen--;
    }
    if (strncmp(candidate, base, blen) != 0) {
        return false;
    }
    return (candidate[blen] == '\0' || candidate[blen] == '/');
}

static bool join_subpath(char *dst, size_t cap, const char *dir, const char *name) {
    if (!dir || !name || cap == 0) {
        return false;
    }
    size_t dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') {
        dlen--;
    }
    int n;
    if (dlen == 1 && dir[0] == '/') {
        n = snprintf(dst, cap, "/%s", name);
    } else {
        n = snprintf(dst, cap, "%.*s/%s", (int)dlen, dir, name);
    }
    return (n > 0 && (size_t)n < cap);
}

static void print_diff_file(WatchContext *ctx, unsigned long sample_num) {
    char diff_name[64];
    char time_name[64];
    char diff_path[PATH_MAX];
    char time_path[PATH_MAX];

    int dn = snprintf(diff_name, sizeof(diff_name), "%06lu.diff", sample_num);
    int tn = snprintf(time_name, sizeof(time_name), "%06lu.time", sample_num);
    if (dn <= 0 || (size_t)dn >= sizeof(diff_name) ||
        tn <= 0 || (size_t)tn >= sizeof(time_name) ||
        !join_subpath(diff_path, sizeof(diff_path), ctx->patches_path, diff_name) ||
        !join_subpath(time_path, sizeof(time_path), ctx->patches_path, time_name)) {
        reply_msg(ctx, "ERROR: sample path too long\n");
        return;
    }

    FILE *tf = fopen(time_path, "r");
    long long unix_ts = 0;
    if (tf) {
        if (fscanf(tf, "%lld", &unix_ts) != 1) {
            unix_ts = 0;
        }
        fclose(tf);
    }

    reply_msg(ctx, "--- Sample %06lu (unix: %lld) ---\n", sample_num, unix_ts);

    FILE *df = fopen(diff_path, "r");
    if (!df) {
        reply_msg(ctx, "(no diff file)\n");
        return;
    }

    char line[4096];
    bool any = false;
    while (fgets(line, sizeof(line), df) != NULL) {
        reply_msg(ctx, "%s", line);
        any = true;
    }
    if (!any) {
        reply_msg(ctx, "(empty patch)\n");
    }
    fclose(df);
}

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

bool open_command_fifo(WatchContext *ctx) {
    unlink(ctx->fifo_path);
    if (mkfifo(ctx->fifo_path, 0666) != 0) {
        return false;
    }

    ctx->fifo_read_fd = open(ctx->fifo_path, O_RDONLY | O_NONBLOCK);
    if (ctx->fifo_read_fd < 0) {
        return false;
    }
    ctx->fifo_dummy_write_fd = open(ctx->fifo_path, O_WRONLY | O_NONBLOCK);
    return true;
}

void close_command_fifo(WatchContext *ctx) {
    if (ctx->fifo_dummy_write_fd >= 0) {
        close(ctx->fifo_dummy_write_fd);
        ctx->fifo_dummy_write_fd = -1;
    }
    if (ctx->fifo_read_fd >= 0) {
        close(ctx->fifo_read_fd);
        ctx->fifo_read_fd = -1;
    }
    unlink(ctx->fifo_path);
}

void execute_command_line(WatchContext *ctx, char *raw_line) {
    char *line = trim_ws(raw_line);
    if (*line == '\0') {
        return;
    }

    char *cmd = strtok(line, " \t");
    if (!cmd) {
        return;
    }

    if (strcmp(cmd, "diff") == 0) {
        if (ctx->sample_seq == 0) {
            reply_msg(ctx, "No samples recorded yet\n");
        } else {
            print_diff_file(ctx, ctx->sample_seq);
        }
        return;
    }

    if (strcmp(cmd, "history") == 0) {
        char *k_str = strtok(NULL, " \t");
        char *ago_str = strtok(NULL, " \t");
        if (!k_str) {
            reply_msg(ctx, "Usage: history K [AGO]\n");
            return;
        }
        unsigned long k = strtoul(k_str, NULL, 10);
        unsigned long ago = ago_str ? strtoul(ago_str, NULL, 10) : 0;

        if (ctx->sample_seq <= ago || k == 0) {
            reply_msg(ctx, "No matching samples in history\n");
            return;
        }

        unsigned long start = ctx->sample_seq - ago;
        unsigned long shown = 0;
        for (unsigned long cur = start; cur >= 1 && shown < k; --cur, ++shown) {
            print_diff_file(ctx, cur);
            if (cur == 1) {
                break;
            }
        }
        return;
    }

    if (strcmp(cmd, "period") == 0) {
        char *ms_str = strtok(NULL, " \t");
        if (!ms_str) {
            reply_msg(ctx, "Usage: period MS\n");
            return;
        }
        long ms = strtol(ms_str, NULL, 10);
        if (ms < MIN_INTERVAL_MS) {
            reply_msg(ctx, "Period must be at least %ld ms\n", MIN_INTERVAL_MS);
            return;
        }
        ctx->interval_ms = ms;
        reply_msg(ctx, "Sampling period set to %ld ms\n", ctx->interval_ms);
        return;
    }

    if (strcmp(cmd, "pid") == 0) {
        char *pid_str = strtok(NULL, " \t");
        if (!pid_str) {
            reply_msg(ctx, "Usage: pid PID\n");
            return;
        }
        pid_t new_pid = (pid_t)strtol(pid_str, NULL, 10);
        char new_cwd[PATH_MAX];
        if (new_pid <= 0 || !resolve_proc_cwd(new_pid, new_cwd, sizeof(new_cwd))) {
            reply_msg(ctx, "ERROR: cannot inspect process %d\n", (int)new_pid);
            return;
        }
        if (path_is_inside_or_equal(new_cwd, ctx->backup_root) ||
            path_is_inside_or_equal(ctx->backup_root, new_cwd)) {
            reply_msg(ctx, "ERROR: backup_dir cannot overlap target cwd %s\n",
                      new_cwd);
            return;
        }

        ctx->target_pid = new_pid;
        sync_proc_stat_file(ctx, new_pid);
        evaluate_and_record_sample(ctx, new_cwd);
        reply_msg(ctx, "Switched to PID %d (cwd: %s)\n", (int)new_pid, new_cwd);
        return;
    }

    if (strcmp(cmd, "restore") == 0) {
        char *num_str = strtok(NULL, " \t");
        char *dir_str = strtok(NULL, " \t");
        if (!num_str || !dir_str) {
            reply_msg(ctx, "Usage: restore NUMBER DIR\n");
            return;
        }
        unsigned long sample_num = strtoul(num_str, NULL, 10);

        char abs_dest[PATH_MAX];
        if (dir_str[0] == '/') {
            int n = snprintf(abs_dest, sizeof(abs_dest), "%s", dir_str);
            if (n <= 0 || (size_t)n >= sizeof(abs_dest)) {
                reply_msg(ctx, "ERROR: destination path too long\n");
                return;
            }
        } else {
            char cwd_buf[PATH_MAX];
            if (!getcwd(cwd_buf, sizeof(cwd_buf))) {
                reply_msg(ctx, "ERROR: getcwd failed\n");
                return;
            }
            if (!join_subpath(abs_dest, sizeof(abs_dest), cwd_buf, dir_str)) {
                reply_msg(ctx, "ERROR: destination path too long\n");
                return;
            }
        }

        struct stat st_check;
        if (stat(abs_dest, &st_check) == 0) {
            reply_msg(ctx, "ERROR: destination %s already exists\n", abs_dest);
            return;
        }
        if (path_is_inside_or_equal(abs_dest, ctx->backup_root)) {
            reply_msg(ctx, "ERROR: destination %s must be outside backup_dir\n",
                      abs_dest);
            return;
        }

        restore_from_sample(ctx, sample_num, abs_dest);
        return;
    }

    if (strcmp(cmd, "stop") == 0) {
        ctx->keep_running = 0;
        reply_msg(ctx, "Stopping monitor...\n");
        return;
    }

    reply_msg(ctx, "Unknown command: %s\n", cmd);
}

static void drain_fd_lines(WatchContext *ctx, int fd, char *accum,
                           size_t *accum_len, size_t accum_cap) {
    char chunk[1024];
    while (1) {
        ssize_t r = read(fd, chunk, sizeof(chunk));
        if (r <= 0) {
            break;
        }
        for (ssize_t i = 0; i < r; ++i) {
            if (chunk[i] == '\n') {
                accum[*accum_len] = '\0';
                execute_command_line(ctx, accum);
                *accum_len = 0;
            } else if (*accum_len + 1 < accum_cap) {
                accum[(*accum_len)++] = chunk[i];
            }
        }
    }
}

void poll_command_sources(WatchContext *ctx, bool read_stdin) {
    static char fifo_buf[4096];
    static size_t fifo_len = 0;
    static char stdin_buf[4096];
    static size_t stdin_len = 0;

    fd_set rfds;
    FD_ZERO(&rfds);
    int max_fd = -1;

    if (ctx->fifo_read_fd >= 0) {
        FD_SET(ctx->fifo_read_fd, &rfds);
        if (ctx->fifo_read_fd > max_fd) {
            max_fd = ctx->fifo_read_fd;
        }
    }
    if (read_stdin) {
        FD_SET(STDIN_FILENO, &rfds);
        if (STDIN_FILENO > max_fd) {
            max_fd = STDIN_FILENO;
        }
    }

    if (max_fd < 0) {
        return;
    }

    struct timeval tv;
    tv.tv_sec = ctx->interval_ms / 1000L;
    tv.tv_usec = (ctx->interval_ms % 1000L) * 1000L;

    int ready = select(max_fd + 1, &rfds, NULL, NULL, &tv);
    if (ready <= 0) {
        return;
    }

    if (ctx->fifo_read_fd >= 0 && FD_ISSET(ctx->fifo_read_fd, &rfds)) {
        drain_fd_lines(ctx, ctx->fifo_read_fd, fifo_buf, &fifo_len,
                       sizeof(fifo_buf));
    }
    if (read_stdin && FD_ISSET(STDIN_FILENO, &rfds)) {
        drain_fd_lines(ctx, STDIN_FILENO, stdin_buf, &stdin_len,
                       sizeof(stdin_buf));
    }
}