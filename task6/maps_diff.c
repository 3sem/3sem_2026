#include "maps_diff.h"

static Snapshot *base_snap = NULL;    
static Snapshot *current_snap = NULL; 
static DiffNode *head = NULL;
static DiffNode *tail = NULL;
static int diff_counter = 0;

static void get_timestamp(char *buf, size_t size) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_info;
    localtime_r(&ts.tv_sec, &tm_info);
    strftime(buf, size, "%H:%M:%S", &tm_info);
    size_t len = strlen(buf);
    snprintf(buf + len, size - len, ".%03ld", ts.tv_nsec / 1000000);
}

static void free_snapshot(Snapshot *snap) {
    if (!snap) return;
    for (size_t i = 0; i < snap->count; i++) {
        free(snap->lines[i]);
    }
    free(snap->lines);
    free(snap);
}

static Snapshot *clone_snapshot(const Snapshot *src) {
    if (!src) return NULL;
    Snapshot *dst = calloc(1, sizeof(Snapshot));
    dst->count = src->count;
    dst->lines = malloc((src->count ? src->count : 1) * sizeof(char *));
    for (size_t i = 0; i < src->count; i++) {
        dst->lines[i] = strdup(src->lines[i]);
    }
    return dst;
}

static Snapshot *capture_maps(pid_t pid) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    FILE *f = fopen(path, "r");
    if (!f) return NULL;

    Snapshot *snap = calloc(1, sizeof(Snapshot));
    size_t cap = 64;
    snap->lines = malloc(cap * sizeof(char *));
    char line[MAX_LINE];

    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (snap->count >= cap) {
            cap *= 2;
            char **tmp = realloc(snap->lines, cap * sizeof(char *));
            if (!tmp) break;
            snap->lines = tmp;
        }
        snap->lines[snap->count++] = strdup(line);
    }
    fclose(f);
    return snap;
}

static int contains_line(const Snapshot *snap, const char *line) {
    if (!snap) return 0;
    for (size_t i = 0; i < snap->count; i++) {
        if (strcmp(snap->lines[i], line) == 0) return 1;
    }
    return 0;
}

static void compute_diffs(const Snapshot *old_s, const Snapshot *new_s, char **fwd_out, char **rev_out) {
    size_t cap_f = 2048, len_f = 0;
    size_t cap_r = 2048, len_r = 0;
    char *fwd = malloc(cap_f);
    char *rev = malloc(cap_r);
    fwd[0] = '\0';
    rev[0] = '\0';

    if (old_s) {
        for (size_t i = 0; i < old_s->count; i++) {
            if (!contains_line(new_s, old_s->lines[i])) {
                size_t need = strlen(old_s->lines[i]) + 5;
                if (len_f + need >= cap_f) { cap_f = (len_f + need) * 2; fwd = realloc(fwd, cap_f); }
                if (len_r + need >= cap_r) { cap_r = (len_r + need) * 2; rev = realloc(rev, cap_r); }
                len_f += snprintf(fwd + len_f, cap_f - len_f, "- %s\n", old_s->lines[i]);
                len_r += snprintf(rev + len_r, cap_r - len_r, "+ %s\n", old_s->lines[i]);
            }
        }
    }

    if (new_s) {
        for (size_t i = 0; i < new_s->count; i++) {
            if (!contains_line(old_s, new_s->lines[i])) {
                size_t need = strlen(new_s->lines[i]) + 5;
                if (len_f + need >= cap_f) { cap_f = (len_f + need) * 2; fwd = realloc(fwd, cap_f); }
                if (len_r + need >= cap_r) { cap_r = (len_r + need) * 2; rev = realloc(rev, cap_r); }
                len_f += snprintf(fwd + len_f, cap_f - len_f, "+ %s\n", new_s->lines[i]);
                len_r += snprintf(rev + len_r, cap_r - len_r, "- %s\n", new_s->lines[i]);
            }
        }
    }

    if (len_f == 0) {
        free(fwd);
        free(rev);
        *fwd_out = NULL;
        *rev_out = NULL;
    } else {
        *fwd_out = fwd;
        *rev_out = rev;
    }
}

void history_init(void) {
    base_snap = NULL;
    current_snap = NULL;
    head = tail = NULL;
    diff_counter = 0;
}

void history_reset_baseline(void) {
    free_snapshot(current_snap);
    current_snap = NULL;
}

void history_take_sample(pid_t pid) {
    Snapshot *next = capture_maps(pid);
    if (!next) return;

    if (!base_snap) {
        base_snap = clone_snapshot(next);
    }

    char *fwd = NULL, *rev = NULL;
    compute_diffs(current_snap, next, &fwd, &rev);
    if (fwd) {
        DiffNode *node = calloc(1, sizeof(DiffNode));
        node->id = ++diff_counter;
        node->pid = pid;
        get_timestamp(node->timestamp, sizeof(node->timestamp));
        node->forward_diff = fwd;
        node->reverse_diff = rev;
        node->prev = tail;
        if (tail) tail->next = node;
        else head = node;
        tail = node;
    }

    free_snapshot(current_snap);
    current_snap = next;
}

void history_get_last(char *out, size_t max_len) {
    if (!tail) {
        snprintf(out, max_len, "Изменений в maps пока не зафиксировано.\n");
        return;
    }
    snprintf(out, max_len, "=== Последний diff #%d [%s] (PID %d) ===\n%s",
             tail->id, tail->timestamp, tail->pid, tail->forward_diff);
}

void history_get_k_back(int k, char *out, size_t max_len) {
    if (!tail || k <= 0) {
        snprintf(out, max_len, "Нет данных за указанный период.\n");
        return;
    }
    DiffNode *cur = tail;
    size_t pos = 0;
    while (cur && k > 0 && pos < max_len - 512) {
        pos += snprintf(out + pos, max_len - pos,
                        "--- Семпл #%d [%s] (PID %d) ---\n%s\n",
                        cur->id, cur->timestamp, cur->pid, cur->forward_diff);
        cur = cur->prev;
        k--;
    }
}

void history_play(int k, int reverse, char *out, size_t max_len) {
    if (!tail || k <= 0) {
        snprintf(out, max_len, "История пуста.\n");
        return;
    }

    size_t pos = 0;
    if (reverse) {
        pos += snprintf(out + pos, max_len - pos,
                        "\033[1;35m<<< ОБРАТНОЕ ПРОИГРЫВАНИЕ (ОТ КОНЦА К НАЧАЛУ) <<<\033[0m\n");
        DiffNode *cur = tail;
        while (cur && k > 0 && pos < max_len - 512) {
            pos += snprintf(out + pos, max_len - pos,
                            "\033[1;33m[Шаг -%d | %s]\033[0m Откат семпла #%d:\n%s\n",
                            cur->id, cur->timestamp, cur->id, cur->reverse_diff);
            cur = cur->prev;
            k--;
        }
    } else {
        pos += snprintf(out + pos, max_len - pos,
                        "\033[1;36m>>> ПРЯМОЕ ПРОИГРЫВАНИЕ ИСТОРИИ >>>\033[0m\n");
        DiffNode *cur = tail;
        while (cur && cur->prev && k > 1) {
            cur = cur->prev;
            k--;
        }
        while (cur && pos < max_len - 512) {
            pos += snprintf(out + pos, max_len - pos,
                            "\033[1;32m[Шаг +%d | %s]\033[0m Применение семпла #%d:\n%s\n",
                            cur->id, cur->timestamp, cur->id, cur->forward_diff);
            cur = cur->next;
        }
    }
}

void history_restore_step(int target_id, char *out, size_t max_len) {
    if (!current_snap || !tail || target_id < 1 || target_id > tail->id) {
        snprintf(out, max_len, "[ERR] Некорректный номер семпла (доступно: 1..%d)\n",
                 tail ? tail->id : 0);
        return;
    }

    Snapshot *restored = clone_snapshot(current_snap);
    DiffNode *cur = tail;

    while (cur && cur->id > target_id) {
        char *copy = strdup(cur->reverse_diff);
        char *line = strtok(copy, "\n");
        while (line) {
            if (strncmp(line, "- ", 2) == 0) {
                const char *target = line + 2;
                for (size_t i = 0; i < restored->count; i++) {
                    if (strcmp(restored->lines[i], target) == 0) {
                        free(restored->lines[i]);
                        restored->lines[i] = restored->lines[restored->count - 1];
                        restored->count--;
                        break;
                    }
                }
            } else if (strncmp(line, "+ ", 2) == 0) {
                restored->lines = realloc(restored->lines, (restored->count + 1) * sizeof(char *));
                restored->lines[restored->count++] = strdup(line + 2);
            }
            line = strtok(NULL, "\n");
        }
        free(copy);
        cur = cur->prev;
    }

    size_t pos = snprintf(out, max_len,
                          "=== Восстановленный /proc/maps на момент семпла #%d ===\n", target_id);
    for (size_t i = 0; i < restored->count && pos < max_len - 256; i++) {
        pos += snprintf(out + pos, max_len - pos, "%s\n", restored->lines[i]);
    }
    free_snapshot(restored);
}

void history_cleanup(void) {
    free_snapshot(base_snap);
    free_snapshot(current_snap);
    base_snap = NULL;
    current_snap = NULL;

    DiffNode *cur = head;
    while (cur) {
        DiffNode *next = cur->next;
        free(cur->forward_diff);
        free(cur->reverse_diff);
        free(cur);
        cur = next;
    }
    head = tail = NULL;
}

