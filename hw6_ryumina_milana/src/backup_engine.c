#include "common_defs.h"

/* ================= helpers ================= */

// создать /tmp/daemon_backups, если её ещё нет
int ensure_backup_dir(void)
{
    struct stat st;
    if (stat(BACKUP_DIR, &st) != 0) {
        if (mkdir(BACKUP_DIR, 0755) != 0) { perror("mkdir backup dir"); return -1; }
    }
    return 0;
}

/* relative path: отрезаем monitored_dir, '/' -> '_'.
   нужно, чтобы full_file1.txt и diff_file1.txt_sample_N лежали в одной плоской папке */
static void make_backup_relative_path(const char *file_path,
                                      const char *monitored_dir,
                                      char *out, size_t out_size)
{
    out[0] = '\0';
    size_t dir_len  = strlen(monitored_dir);
    size_t file_len = strlen(file_path);

    const char *rel = file_path;
    // файл внутри monitored_dir? тогда берём хвост после префикса
    if (file_len > dir_len && strncmp(file_path, monitored_dir, dir_len) == 0) {
        rel = file_path + dir_len;
        if (*rel == '/') rel++;
    } else {
        // не внутри — fallback: только basename
        const char *slash = strrchr(file_path, '/');
        rel = slash ? slash + 1 : file_path;
    }
    strncpy(out, rel, out_size - 1);
    out[out_size - 1] = '\0';
    // '/' -> '_': file1.txt остаётся, sub/a.txt -> sub_a.txt
    for (size_t i = 0; out[i]; i++)
        if (out[i] == '/') out[i] = '_';
}

/* п.4: эвристика вместо popen("file ...").
   читаем первые 512 байт; есть NUL -> бинарь, нет -> текст */
static bool is_text_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    unsigned char buf[512];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    for (size_t i = 0; i < n; i++)
        if (buf[i] == 0) return false;
    return true;
}

// простое копирование файла (rb/wb), без метаданных
static int copy_file(const char *src_path, const char *dst_path)
{
    FILE *src = fopen(src_path, "rb");
    if (!src) return -1;
    FILE *dst = fopen(dst_path, "wb");
    if (!dst) { fclose(src); return -1; }

    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), src)) > 0)
        if (fwrite(buf, 1, n, dst) != n) { fclose(src); fclose(dst); return -1; }

    fclose(src); fclose(dst);
    return 0;
}

/* рекурсивный обход: собираем пути всех текстовых файлов.
   *files растёт через realloc, count — счётчик. Возвращаем новый count. */
static size_t collect_text_files(const char *dir, char ***files, size_t count)
{
    DIR *d = opendir(dir);
    if (!d) return count;

    struct dirent *e;
    struct stat   info;
    char          full[PATH_MAX];

    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(full, sizeof(full), "%s/%s", dir, e->d_name);
        if (stat(full, &info) != 0) continue;

        if (S_ISDIR(info.st_mode)) {
            // поддиректория -> рекурсия
            count = collect_text_files(full, files, count);
        } else if (S_ISREG(info.st_mode)) {
            if (!is_text_file(full)) continue;   // бинарь пропускаем
            char **tmp = realloc(*files, (count + 1) * sizeof(char*));
            if (!tmp) break;
            *files = tmp;
            (*files)[count++] = strdup(full);
        }
    }
    closedir(d);
    return count;
}

// освободить массив строк
static void free_files(char **files, size_t count)
{
    if (!files) return;
    for (size_t i = 0; i < count; i++) free(files[i]);
    free(files);
}

/* diff -u old new -> в diff_path.
   Сначала пишем метаданные (# Timestamp / # Sample / # Old / # New / ---),
   потом тело diff'а. Тело потом отрезается в restore перед patch. */
static int save_diff(const char *old_file, const char *new_file,
                     const char *diff_path, time_t ts, int sample)
{
    char cmd[2048];
    snprintf(cmd, sizeof(cmd), "diff -u \"%s\" \"%s\" 2>/dev/null",
             old_file, new_file);

    FILE *fp = popen(cmd, "r");          // stdout diff'а читаем как pipe
    if (!fp) { perror("popen diff"); return -1; }

    FILE *out = fopen(diff_path, "w");
    if (!out) { perror("fopen diff"); pclose(fp); return -1; }

    // шапка: её потом отрезают в restore (см. clean_diff_path)
    fprintf(out, "# Timestamp: %ld\n# Sample: %d\n# Old: %s\n# New: %s\n---\n",
            (long)ts, sample, old_file, new_file);

    char line[4096];
    while (fgets(line, sizeof(line), fp) != NULL)
        fputs(line, out);

    pclose(fp);
    fclose(out);
    return 0;
}

/* ================= full backup ================= */

// первый семпл: копируем все текстовые файлы в full_<rel>
int create_full_backup(MonitorState *state)
{
    if (ensure_backup_dir() != 0) return -1;

    char  **files = NULL;
    size_t  n = collect_text_files(state->monitored_dir, &files, 0);

    char rel[MAX_PATH_LEN], dst[MAX_PATH_LEN];
    for (size_t i = 0; i < n; i++) {
        make_backup_relative_path(files[i], state->monitored_dir, rel, sizeof(rel));
        snprintf(dst, sizeof(dst), "%s/full_%s", BACKUP_DIR, rel);
        if (copy_file(files[i], dst) != 0)
            fprintf(stderr, "[full] failed: %s\n", files[i]);
    }

    free_files(files, n);
    state->first_backup_done = true;
    fprintf(stderr, "[full] %zu file(s) backed up\n", n);
    return 0;
}

/* ================= stat-based change detection ================= */

/* обход state->files[] + свежий collect_text_files:
   - файл есть в state и mtime/size те же -> не changed
   - файл есть, но mtime/size другие (или exists=false) -> changed
   - файла нет в state -> новый -> changed, добавляем в files[]
   - файл был в state, но пропал из текущего списка -> exists=false, changed
   Возвращаем число changed. */
static size_t find_changed_files(MonitorState *state)
{
    size_t changed = 0;
    char  **current = NULL;
    size_t  cur_n = collect_text_files(state->monitored_dir, &current, 0);
    bool    seen[MAX_FILES] = {0};   // какие из state->files[] ещё существуют

    for (size_t i = 0; i < cur_n; i++) {
        struct stat st;
        if (stat(current[i], &st) != 0) continue;

        bool found = false;
        for (size_t j = 0; j < state->file_count; j++) {
            if (strcmp(state->files[j].path, current[i]) == 0) {
                found = true;
                seen[j] = true;
                // сравнение с прошлым семплом
                if (state->files[j].mtime != st.st_mtime ||
                    state->files[j].size  != st.st_size ||
                    !state->files[j].exists) {
                    changed++;
                }
                // обновляем «память»
                state->files[j].mtime  = st.st_mtime;
                state->files[j].size   = st.st_size;
                state->files[j].exists = true;
                break;
            }
        }

        // новый файл, ещё не в state->files[]
        if (!found && state->file_count < MAX_FILES) {
            strncpy(state->files[state->file_count].path,
                    current[i], MAX_PATH_LEN - 1);
            state->files[state->file_count].path[MAX_PATH_LEN - 1] = '\0';
            state->files[state->file_count].mtime  = st.st_mtime;
            state->files[state->file_count].size   = st.st_size;
            state->files[state->file_count].exists = true;
            seen[state->file_count] = true;
            state->file_count++;
            changed++;
        }
    }

    // пропавшие: были в state, но не seen[] -> помечаем exists=false
    for (size_t j = 0; j < state->file_count; j++) {
        if (!seen[j] && state->files[j].exists) {
            state->files[j].exists = false;
            changed++;
        }
    }

    free_files(current, cur_n);
    return changed;
}

/* ================= incremental backup ================= */

/* для каждого changed файла:
   - удалён -> пишем маркер "# DELETED" в diff_<rel>_sample_N
   - новый (нет full_) -> снапшот в full_<rel> (дифф не пишем, базы не было)
   - изменён (есть full_) -> save_diff(full_, file, diff_<rel>_sample_N)
   Возвращаем число changed. */
int create_incremental_backup(MonitorState *state)
{
    if (ensure_backup_dir() != 0) return -1;

    size_t changed = find_changed_files(state);
    if (changed == 0) return 0;

    time_t now = time(NULL);
    char   rel[MAX_PATH_LEN], old_bkp[MAX_PATH_LEN], diff_path[MAX_PATH_LEN];

    for (size_t j = 0; j < state->file_count; j++) {
        FileInfo *fi = &state->files[j];

        struct stat st;
        bool exists_now = (stat(fi->path, &st) == 0);

        make_backup_relative_path(fi->path, state->monitored_dir, rel, sizeof(rel));
        snprintf(old_bkp,   sizeof(old_bkp),
                 "%s/full_%s", BACKUP_DIR, rel);
        snprintf(diff_path, sizeof(diff_path),
                 "%s/diff_%s_sample_%d", BACKUP_DIR, rel, state->current_sample);

        struct stat bst;
        bool have_base = (stat(old_bkp, &bst) == 0);

        if (!exists_now) {
            // удалён: маркер, full_ остаётся для восстановления
            FILE *m = fopen(diff_path, "w");
            if (m) {
                fprintf(m, "# Timestamp: %ld\n# Sample: %d\n# DELETED: %s\n",
                        (long)now, state->current_sample, fi->path);
                fclose(m);
            }
            continue;
        }

        if (!have_base) {
            // новый файл: снапшот как база, diff не нужен
            if (copy_file(fi->path, old_bkp) != 0)
                fprintf(stderr, "[incr] snapshot failed: %s\n", fi->path);
            continue;
        }

        // существующий: diff база -> текущее
        save_diff(old_bkp, fi->path, diff_path, now, state->current_sample);
    }

    return (int)changed;
}

/* ================= restore одного файла (с _restored_N + хеш) ================= */

/* Восстановление НЕ затирает оригинал: пишет <name>_restored_<N><ext>
   (или restored_<hash>_<N>, если расширения нет).
   Логика:
     1. копия full_<rel> -> temp_file
     2. diff_<rel>_sample_N -> clean_diff_path (без # / ---)
     3. если в диффе "# DELETED" -> патч НЕ применяем, оставляем базу
        иначе patch -u temp_file < clean_diff_path
     4. temp_file -> <monitored_dir>/<restored_filename>
     5. temp_file / clean_diff_path удаляем */
int restore_file_to_sample(MonitorState *state, const char *filename, int target_sample)
{
    if (filename == NULL || strlen(filename) == 0) {
        fprintf(stderr, "[restore] invalid filename\n");
        return -1;
    }
    if (target_sample < 0 || target_sample > state->current_sample) {
        fprintf(stderr, "[restore] invalid sample %d (current %d)\n",
                target_sample, state->current_sample);
        return -1;
    }

    // filename может быть и относительным, и полным
    char file_path[MAX_PATH_LEN] = "";
    if (filename[0] == '/') {
        snprintf(file_path, sizeof(file_path), "%s", filename);
    } else {
        snprintf(file_path, sizeof(file_path), "%s/%s",
                 state->monitored_dir, filename);
    }

    char relative_path[MAX_PATH_LEN] = "";
    make_backup_relative_path(file_path, state->monitored_dir,
                              relative_path, sizeof(relative_path));

    char base_backup_path[MAX_PATH_LEN] = "";
    snprintf(base_backup_path, sizeof(base_backup_path),
             "%s/full_%s", BACKUP_DIR, relative_path);

    struct stat st;
    if (stat(base_backup_path, &st) != 0) {
        fprintf(stderr, "[restore] base backup not found: %s\n", base_backup_path);
        return -1;
    }

    // temp_file: сюда собираем результат до финальной записи
    char temp_file[MAX_PATH_LEN] = "";
    snprintf(temp_file, sizeof(temp_file),
             "%s/temp_restore_%s_%d",
             BACKUP_DIR, relative_path, getpid());

    if (copy_file(base_backup_path, temp_file) != 0) {
        fprintf(stderr, "[restore] failed to copy base to temp\n");
        return -1;
    }

    char diff_path[MAX_PATH_LEN] = "";
    snprintf(diff_path, sizeof(diff_path),
             "%s/diff_%s_sample_%d",
             BACKUP_DIR, relative_path, target_sample);

    bool deleted_marker = false;
    if (stat(diff_path, &st) == 0) {
        FILE *diff_fp = fopen(diff_path, "r");
        if (diff_fp != NULL) {
            // clean_diff: diff без шапки (# / ---), чтобы patch не ругался
            char clean_diff_path[MAX_PATH_LEN] = "";
            snprintf(clean_diff_path, sizeof(clean_diff_path),
                     "%s/temp_clean_diff_%s_%d_%d",
                     BACKUP_DIR, relative_path, target_sample, getpid());

            FILE *clean_diff_fp = fopen(clean_diff_path, "w");
            if (clean_diff_fp != NULL) {
                char line[4096];
                bool past_metadata = false;
                while (fgets(line, sizeof(line), diff_fp) != NULL) {
                    if (line[0] == '#') {
                        // "# DELETED" -> помечаем, патч не нужен
                        if (strstr(line, "# DELETED")) deleted_marker = true;
                        continue;
                    }
                    if (strncmp(line, "---\n", 4) == 0) {
                        // разделитель шапки; дальше — тело diff'а
                        past_metadata = true;
                        continue;
                    }
                    if (past_metadata || line[0] != '#')
                        fputs(line, clean_diff_fp);
                }
                fclose(clean_diff_fp);
            }
            fclose(diff_fp);

            if (deleted_marker) {
                // файл был удалён — оставляем базу как есть
                fprintf(stderr, "[restore] sample %d is DELETED; using base as-is\n",
                        target_sample);
            } else {
                // применяем патч к temp_file
                char patch_cmd[3 * MAX_PATH_LEN];
                snprintf(patch_cmd, sizeof(patch_cmd),
                         "patch -u '%s' < '%s' 2>/dev/null",
                         temp_file, clean_diff_path);
                int patch_result = system(patch_cmd);
                if (patch_result != 0) {
                    fprintf(stderr, "[restore] patch failed for sample %d\n",
                            target_sample);
                    unlink(clean_diff_path);
                    unlink(temp_file);
                    return -1;
                }
            }
            unlink(clean_diff_path);
        }
    } else {
        // диффа нет (на этом семпле файл не менялся) — берём базу
        fprintf(stderr, "[restore] no diff for sample %d, using base as-is\n",
                target_sample);
    }

    /* имя восстановленного файла: _restored_N или restored_<hash>_N */
    const char *file_basename = strrchr(file_path, '/');
    if (file_basename) file_basename++; else file_basename = file_path;

    char restored_filename[MAX_PATH_LEN] = "";
    const char *dot = strrchr(file_basename, '.');
    if (dot != NULL) {
        // есть расширение: file1.txt -> file1_restored_N.txt
        size_t name_len = dot - file_basename;
        snprintf(restored_filename, sizeof(restored_filename),
                 "%.*s_restored_%d%s",
                 (int)name_len, file_basename, target_sample, dot);
    } else {
        // без расширения: hash от имени + _N
        unsigned int hash = 0;
        for (const char *p = file_basename; *p; p++)
            hash = hash * 31 + *p;
        snprintf(restored_filename, sizeof(restored_filename),
                 "restored_%08x_%d", hash, target_sample);
    }

    char restored_file_path[MAX_PATH_LEN] = "";
    snprintf(restored_file_path, sizeof(restored_file_path), "%s/%s",
             state->monitored_dir, restored_filename);

    if (copy_file(temp_file, restored_file_path) != 0) {
        fprintf(stderr, "[restore] failed to write %s\n", restored_file_path);
        unlink(temp_file);
        return -1;
    }
    unlink(temp_file);

    fprintf(stderr, "[restore] %s -> sample %d as %s\n",
            filename, target_sample, restored_filename);
    return 0;
}

/* ================= show ================= */

/* печатаем все diff_*_sample_<N> через shell-glob.
   Через popen("for f in ...; cat") — проще, чем тащить glob.h. */
int show_sample(MonitorState *state, int sample, char *out, size_t out_len)
{
    if (sample < 0 || sample > state->current_sample) return -1;

    size_t used = 0;
    out[0] = '\0';

    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "for f in %s/diff_*_sample_%d; do "
             "[ -f \"$f\" ] || continue; "
             "echo \"=== $f ===\"; "
             "cat \"$f\"; "
             "echo; "
             "done", BACKUP_DIR, sample);

    FILE *fp = popen(cmd, "r");
    if (!fp) return -1;

    char buf[4096];
    while (fgets(buf, sizeof(buf), fp)) {
        size_t n = strlen(buf);
        if (used + n + 1 >= out_len) break;   // не переполнить out
        memcpy(out + used, buf, n);
        used += n;
        out[used] = '\0';
    }
    pclose(fp);

    if (used == 0) return -1;   // ничего не нашли — «no diffs»
    return 0;
}