#include "watch_engine.h"

static bool join_path(char *dst, size_t cap, const char *a, const char *b) {
    if (!a || !b || cap == 0) {
        return false;
    }
    size_t alen = strlen(a);
    while (alen > 1 && a[alen - 1] == '/') {
        alen--;
    }
    size_t blen = strlen(b);
    while (blen > 0 && b[0] == '/') {
        b++;
        blen--;
    }

    int n;
    if (alen == 1 && a[0] == '/') {
        n = snprintf(dst, cap, "/%s", b);
    } else {
        n = snprintf(dst, cap, "%.*s/%s", (int)alen, a, b);
    }
    return (n > 0 && (size_t)n < cap);
}

static bool remove_tree_recursive(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        return (errno == ENOENT);
    }

    if (!S_ISDIR(st.st_mode)) {
        return (unlink(path) == 0);
    }

    DIR *dir = opendir(path);
    if (!dir) {
        return false;
    }

    struct dirent *ent;
    bool ok = true;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char child[PATH_MAX];
        if (!join_path(child, sizeof(child), path, ent->d_name)) {
            ok = false;
            break;
        }
        if (!remove_tree_recursive(child)) {
            ok = false;
            break;
        }
    }
    closedir(dir);

    if (ok && rmdir(path) != 0) {
        ok = false;
    }
    return ok;
}

static bool copy_single_entry(const char *src, const char *dst,
                              const struct stat *st) {
    if (S_ISLNK(st->st_mode)) {
        char target[PATH_MAX];
        ssize_t len = readlink(src, target, sizeof(target) - 1);
        if (len < 0) {
            return false;
        }
        target[len] = '\0';
        unlink(dst);
        return (symlink(target, dst) == 0);
    }

    if (S_ISREG(st->st_mode)) {
        int in_fd = open(src, O_RDONLY);
        if (in_fd < 0) {
            return false;
        }
        int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, st->st_mode & 0777);
        if (out_fd < 0) {
            close(in_fd);
            return false;
        }

        char buf[65536];
        bool ok = true;
        while (1) {
            ssize_t r = read(in_fd, buf, sizeof(buf));
            if (r == 0) {
                break;
            }
            if (r < 0) {
                if (errno == EINTR) {
                    continue;
                }
                ok = false;
                break;
            }
            ssize_t off = 0;
            while (off < r) {
                ssize_t w = write(out_fd, buf + off, (size_t)(r - off));
                if (w < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    ok = false;
                    break;
                }
                off += w;
            }
            if (!ok) {
                break;
            }
        }

        close(in_fd);
        if (close(out_fd) != 0) {
            ok = false;
        }
        return ok;
    }

    if (S_ISFIFO(st->st_mode)) {
        unlink(dst);
        return (mkfifo(dst, st->st_mode & 0777) == 0);
    }

    return true;
}

static bool copy_tree_recursive(const char *src_dir, const char *dst_dir) {
    struct stat root_st;
    if (lstat(src_dir, &root_st) != 0 || !S_ISDIR(root_st.st_mode)) {
        return false;
    }

    mode_t dir_mode = (root_st.st_mode & 0777) ? (root_st.st_mode & 0777) : 0755;
    if (mkdir(dst_dir, dir_mode) != 0 && errno != EEXIST) {
        return false;
    }

    DIR *dir = opendir(src_dir);
    if (!dir) {
        return false;
    }

    struct dirent *ent;
    bool ok = true;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char s_child[PATH_MAX];
        char d_child[PATH_MAX];
        if (!join_path(s_child, sizeof(s_child), src_dir, ent->d_name) ||
            !join_path(d_child, sizeof(d_child), dst_dir, ent->d_name)) {
            ok = false;
            break;
        }

        struct stat st;
        if (lstat(s_child, &st) != 0) {
            ok = false;
            break;
        }

        if (S_ISDIR(st.st_mode)) {
            if (!copy_tree_recursive(s_child, d_child)) {
                ok = false;
                break;
            }
        } else {
            if (!copy_single_entry(s_child, d_child, &st)) {
                ok = false;
                break;
            }
        }
    }

    closedir(dir);
    return ok;
}

static bool manifest_push(EntryManifest *m, const char *rel,
                         const struct stat *st) {
    if (m->count == m->capacity) {
        size_t next_cap = (m->capacity == 0) ? 64 : m->capacity * 2;
        TrackedEntry *grown = realloc(m->items, next_cap * sizeof(TrackedEntry));
        if (!grown) {
            return false;
        }
        m->items = grown;
        m->capacity = next_cap;
    }

    TrackedEntry *e = &m->items[m->count++];
    memset(e, 0, sizeof(*e));
    int n = snprintf(e->rel_path, sizeof(e->rel_path), "%s", rel);
    if (n <= 0 || (size_t)n >= sizeof(e->rel_path)) {
        m->count--;
        return false;
    }
    e->mode = st->st_mode;
    e->size = st->st_size;
    e->is_dir = S_ISDIR(st->st_mode);
    e->is_symlink = S_ISLNK(st->st_mode);
    e->mtime_sec = st->st_mtim.tv_sec;
    e->mtime_nsec = st->st_mtim.tv_nsec;
    return true;
}

static bool scan_dir_manifest(const char *base_dir, const char *rel_prefix,
                              EntryManifest *out) {
    char current_scan[PATH_MAX];
    if (rel_prefix[0] == '\0') {
        int n = snprintf(current_scan, sizeof(current_scan), "%s", base_dir);
        if (n <= 0 || (size_t)n >= sizeof(current_scan)) {
            return false;
        }
    } else {
        if (!join_path(current_scan, sizeof(current_scan), base_dir, rel_prefix)) {
            return false;
        }
    }

    DIR *dir = opendir(current_scan);
    if (!dir) {
        return false;
    }

    struct dirent *ent;
    bool ok = true;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }

        char rel_child[PATH_MAX];
        if (rel_prefix[0] == '\0') {
            int n = snprintf(rel_child, sizeof(rel_child), "%s", ent->d_name);
            if (n <= 0 || (size_t)n >= sizeof(rel_child)) {
                ok = false;
                break;
            }
        } else {
            if (!join_path(rel_child, sizeof(rel_child), rel_prefix, ent->d_name)) {
                ok = false;
                break;
            }
        }

        char abs_child[PATH_MAX];
        if (!join_path(abs_child, sizeof(abs_child), base_dir, rel_child)) {
            ok = false;
            break;
        }

        struct stat st;
        if (lstat(abs_child, &st) != 0) {
            ok = false;
            break;
        }

        if (!manifest_push(out, rel_child, &st)) {
            ok = false;
            break;
        }

        if (S_ISDIR(st.st_mode)) {
            if (!scan_dir_manifest(base_dir, rel_child, out)) {
                ok = false;
                break;
            }
        }
    }

    closedir(dir);
    return ok;
}

static int cmp_entries(const void *a, const void *b) {
    const TrackedEntry *ea = (const TrackedEntry *)a;
    const TrackedEntry *eb = (const TrackedEntry *)b;
    return strcmp(ea->rel_path, eb->rel_path);
}

static bool manifests_differ(const EntryManifest *a, const EntryManifest *b) {
    if (a->count != b->count) {
        return true;
    }
    for (size_t i = 0; i < a->count; ++i) {
        const TrackedEntry *ea = &a->items[i];
        const TrackedEntry *eb = &b->items[i];
        if (strcmp(ea->rel_path, eb->rel_path) != 0 ||
            ea->mode != eb->mode ||
            ea->size != eb->size ||
            ea->mtime_sec != eb->mtime_sec ||
            ea->mtime_nsec != eb->mtime_nsec) {
            return true;
        }
    }
    return false;
}

void free_manifest(EntryManifest *manifest) {
    free(manifest->items);
    manifest->items = NULL;
    manifest->count = 0;
    manifest->capacity = 0;
}

bool resolve_proc_cwd(pid_t pid, char *out_cwd, size_t cap) {
    char link_path[128];
    int n = snprintf(link_path, sizeof(link_path), "/proc/%d/cwd", (int)pid);
    if (n <= 0 || (size_t)n >= sizeof(link_path)) {
        return false;
    }
    ssize_t len = readlink(link_path, out_cwd, cap - 1);
    if (len < 0) {
        return false;
    }
    out_cwd[len] = '\0';
    return true;
}

bool sync_proc_stat_file(WatchContext *ctx, pid_t pid) {
    char src_stat[128];
    int n = snprintf(src_stat, sizeof(src_stat), "/proc/%d/stat", (int)pid);
    if (n <= 0 || (size_t)n >= sizeof(src_stat)) {
        return false;
    }

    int in_fd = open(src_stat, O_RDONLY);
    if (in_fd < 0) {
        return false;
    }

    int out_fd = open(ctx->stat_copy_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        close(in_fd);
        return false;
    }

    char buf[4096];
    bool ok = true;
    while (1) {
        ssize_t r = read(in_fd, buf, sizeof(buf));
        if (r == 0) {
            break;
        }
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = write(out_fd, buf + off, (size_t)(r - off));
            if (w < 0) {
                if (errno == EINTR) {
                    continue;
                }
                ok = false;
                break;
            }
            off += w;
        }
        if (!ok) {
            break;
        }
    }

    close(in_fd);
    if (close(out_fd) != 0) {
        ok = false;
    }
    return ok;
}

bool prepare_backup_layout(WatchContext *ctx) {
    if (mkdir(ctx->backup_root, 0755) != 0 && errno != EEXIST) {
        return false;
    }
    if (!join_path(ctx->baseline_path, sizeof(ctx->baseline_path),
                   ctx->backup_root, BASELINE_DIR_NAME) ||
        !join_path(ctx->current_path, sizeof(ctx->current_path),
                   ctx->backup_root, CURRENT_DIR_NAME) ||
        !join_path(ctx->patches_path, sizeof(ctx->patches_path),
                   ctx->backup_root, PATCHES_DIR_NAME) ||
        !join_path(ctx->stat_copy_path, sizeof(ctx->stat_copy_path),
                   ctx->backup_root, PROC_STAT_COPY_NAME) ||
        !join_path(ctx->stage_path, sizeof(ctx->stage_path),
                   ctx->backup_root, STAGE_DIR_NAME) ||
        !join_path(ctx->retired_path, sizeof(ctx->retired_path),
                   ctx->backup_root, RETIRED_DIR_NAME) ||
        !join_path(ctx->fifo_path, sizeof(ctx->fifo_path),
                   ctx->backup_root, CMD_PIPE_NAME) ||
        !join_path(ctx->log_path, sizeof(ctx->log_path),
                   ctx->backup_root, DAEMON_LOG_NAME)) {
        return false;
    }

    remove_tree_recursive(ctx->stage_path);
    remove_tree_recursive(ctx->retired_path);

    if (mkdir(ctx->patches_path, 0755) != 0 && errno != EEXIST) {
        return false;
    }
    return true;
}

bool capture_initial_baseline(WatchContext *ctx, const char *target_dir) {
    remove_tree_recursive(ctx->baseline_path);
    remove_tree_recursive(ctx->current_path);

    if (!copy_tree_recursive(target_dir, ctx->baseline_path)) {
        return false;
    }
    if (!copy_tree_recursive(target_dir, ctx->current_path)) {
        return false;
    }

    free_manifest(&ctx->last_manifest);
    if (!scan_dir_manifest(target_dir, "", &ctx->last_manifest)) {
        return false;
    }
    if (ctx->last_manifest.count > 1) {
        qsort(ctx->last_manifest.items, ctx->last_manifest.count,
              sizeof(TrackedEntry), cmp_entries);
    }
    return true;
}

bool evaluate_and_record_sample(WatchContext *ctx, const char *target_dir) {
    EntryManifest fresh = {0};
    if (!scan_dir_manifest(target_dir, "", &fresh)) {
        free_manifest(&fresh);
        return false;
    }
    if (fresh.count > 1) {
        qsort(fresh.items, fresh.count, sizeof(TrackedEntry), cmp_entries);
    }

    if (!manifests_differ(&ctx->last_manifest, &fresh)) {
        free_manifest(&fresh);
        return true;
    }

    remove_tree_recursive(ctx->stage_path);
    if (!copy_tree_recursive(target_dir, ctx->stage_path)) {
        remove_tree_recursive(ctx->stage_path);
        free_manifest(&fresh);
        return false;
    }

    unsigned long next_id = ctx->sample_seq + 1;
    char diff_name[64];
    char time_name[64];
    char diff_file[PATH_MAX];
    char time_file[PATH_MAX];

    int dn = snprintf(diff_name, sizeof(diff_name), "%06lu.diff", next_id);
    int tn = snprintf(time_name, sizeof(time_name), "%06lu.time", next_id);
    if (dn <= 0 || (size_t)dn >= sizeof(diff_name) ||
        tn <= 0 || (size_t)tn >= sizeof(time_name) ||
        !join_path(diff_file, sizeof(diff_file), ctx->patches_path, diff_name) ||
        !join_path(time_file, sizeof(time_file), ctx->patches_path, time_name)) {
        remove_tree_recursive(ctx->stage_path);
        free_manifest(&fresh);
        return false;
    }

    char *const diff_argv[] = {
        "diff", "-ruN", ctx->current_path, ctx->stage_path, NULL
    };

    pid_t pid = fork();
    if (pid < 0) {
        remove_tree_recursive(ctx->stage_path);
        free_manifest(&fresh);
        return false;
    }
    if (pid == 0) {
        int dfd = open(diff_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (dfd < 0) {
            _exit(2);
        }
        dup2(dfd, STDOUT_FILENO);
        close(dfd);
        execvp(diff_argv[0], diff_argv);
        _exit(2);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) ||
        WEXITSTATUS(status) > 1) {
        unlink(diff_file);
        remove_tree_recursive(ctx->stage_path);
        free_manifest(&fresh);
        return false;
    }

    FILE *tf = fopen(time_file, "w");
    if (!tf) {
        unlink(diff_file);
        remove_tree_recursive(ctx->stage_path);
        free_manifest(&fresh);
        return false;
    }
    fprintf(tf, "%lld\n", (long long)time(NULL));
    fclose(tf);

    remove_tree_recursive(ctx->retired_path);
    if (rename(ctx->current_path, ctx->retired_path) != 0) {
        remove_tree_recursive(ctx->stage_path);
        free_manifest(&fresh);
        return false;
    }
    if (rename(ctx->stage_path, ctx->current_path) != 0) {
        rename(ctx->retired_path, ctx->current_path);
        free_manifest(&fresh);
        return false;
    }
    remove_tree_recursive(ctx->retired_path);

    ctx->sample_seq = next_id;
    free_manifest(&ctx->last_manifest);
    ctx->last_manifest = fresh;

    log_msg(ctx, "INFO", "Recorded sample %06lu", ctx->sample_seq);
    return true;
}

bool restore_from_sample(WatchContext *ctx, unsigned long sample_num,
                         const char *dest_dir) {
    if (sample_num > ctx->sample_seq) {
        reply_msg(ctx, "ERROR: sample %lu does not exist (latest: %lu)\n",
                  sample_num, ctx->sample_seq);
        return false;
    }

    if (!copy_tree_recursive(ctx->baseline_path, dest_dir)) {
        reply_msg(ctx, "ERROR: failed to copy baseline to %s\n", dest_dir);
        return false;
    }

    for (unsigned long i = 1; i <= sample_num; ++i) {
        char diff_name[64];
        char diff_file[PATH_MAX];
        int dn = snprintf(diff_name, sizeof(diff_name), "%06lu.diff", i);
        if (dn <= 0 || (size_t)dn >= sizeof(diff_name) ||
            !join_path(diff_file, sizeof(diff_file), ctx->patches_path, diff_name)) {
            reply_msg(ctx, "ERROR: patch path too long for sample %lu\n", i);
            return false;
        }

        struct stat st;
        if (stat(diff_file, &st) != 0) {
            reply_msg(ctx, "ERROR: missing patch %s\n", diff_file);
            return false;
        }
        if (st.st_size == 0) {
            continue;
        }

        pid_t pid = fork();
        if (pid < 0) {
            return false;
        }
        if (pid == 0) {
            int pfd = open(diff_file, O_RDONLY);
            if (pfd < 0) {
                _exit(2);
            }
            dup2(pfd, STDIN_FILENO);
            close(pfd);

            char *const patch_argv[] = {
                "patch", "-s", "-p2", "-d", (char *)dest_dir, NULL
            };
            execvp(patch_argv[0], patch_argv);
            _exit(2);
        }

        int status = 0;
        if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) ||
            WEXITSTATUS(status) != 0) {
            reply_msg(ctx, "ERROR: failed applying patch %06lu\n", i);
            return false;
        }
    }

    reply_msg(ctx, "Restored sample %lu into %s\n", sample_num, dest_dir);
    return true;
}