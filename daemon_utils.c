#include "watch_engine.h"

static volatile sig_atomic_t g_term_flag = 0;

static void handle_stop_signal(int sig) {
    (void)sig;
    g_term_flag = 1;
}

bool setup_signal_handlers(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_stop_signal;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGINT, &sa, NULL) != 0) {
        return false;
    }
    if (sigaction(SIGTERM, &sa, NULL) != 0) {
        return false;
    }
    signal(SIGPIPE, SIG_IGN);
    return true;
}

bool become_background_daemon(WatchContext *ctx) {
    pid_t pid = fork();
    if (pid < 0) {
        return false;
    }
    if (pid > 0) {
        _exit(EXIT_SUCCESS);
    }

    if (setsid() < 0) {
        return false;
    }

    pid_t pid2 = fork();
    if (pid2 < 0) {
        return false;
    }
    if (pid2 > 0) {
        _exit(EXIT_SUCCESS);
    }

    if (chdir("/") != 0) {
        return false;
    }

    int log_fd = open(ctx->log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (log_fd < 0) {
        return false;
    }

    int null_fd = open("/dev/null", O_RDONLY);
    if (null_fd >= 0) {
        dup2(null_fd, STDIN_FILENO);
        if (null_fd > STDERR_FILENO) {
            close(null_fd);
        }
    }

    dup2(log_fd, STDOUT_FILENO);
    dup2(log_fd, STDERR_FILENO);
    if (log_fd > STDERR_FILENO) {
        close(log_fd);
    }

    ctx->out_stream = stdout;
    setvbuf(ctx->out_stream, NULL, _IOLBF, 0);
    return true;
}

void log_msg(WatchContext *ctx, const char *level, const char *fmt, ...) {
    FILE *out = ctx->out_stream ? ctx->out_stream : stdout;
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);

    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_now);

    fprintf(out, "[%s] [%s] ", ts, level);
    va_list args;
    va_start(args, fmt);
    vfprintf(out, fmt, args);
    va_end(args);
    fputc('\n', out);
    fflush(out);
}

void reply_msg(WatchContext *ctx, const char *fmt, ...) {
    FILE *out = ctx->out_stream ? ctx->out_stream : stdout;
    va_list args;
    va_start(args, fmt);
    vfprintf(out, fmt, args);
    va_end(args);
    fflush(out);
}