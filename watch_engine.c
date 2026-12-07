#include "watch_engine.h"

int run_watch_loop(WatchContext *ctx) {
    char target_cwd[PATH_MAX];
    if (!resolve_proc_cwd(ctx->target_pid, target_cwd, sizeof(target_cwd))) {
        log_msg(ctx, "ERROR", "Cannot resolve cwd for PID %d", (int)ctx->target_pid);
        return 1;
    }

    sync_proc_stat_file(ctx, ctx->target_pid);
    if (!capture_initial_baseline(ctx, target_cwd)) {
        log_msg(ctx, "ERROR", "Failed capturing baseline from %s", target_cwd);
        return 1;
    }

    log_msg(ctx, "INFO", "Monitoring PID %d (%s) every %ld ms",
            (int)ctx->target_pid, target_cwd, ctx->interval_ms);

    while (ctx->keep_running) {
        poll_command_sources(ctx, !ctx->daemon_mode);
        if (!ctx->keep_running) {
            break;
        }

        if (resolve_proc_cwd(ctx->target_pid, target_cwd, sizeof(target_cwd))) {
            evaluate_and_record_sample(ctx, target_cwd);
        } else {
            log_msg(ctx, "WARN", "Target PID %d vanished; waiting for new PID or stop",
                    (int)ctx->target_pid);
        }
    }

    log_msg(ctx, "INFO", "Monitor stopped cleanly");
    return 0;
}