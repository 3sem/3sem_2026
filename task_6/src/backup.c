#include "backup.h"
#include "util.h"

#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_DEPTH 16

typedef void (*FileHandler)(Backup* b, const char* rel, void* arg);

static void Walk(Backup* b, const char* root, const char* rel, int depth,
                 FileHandler handler, void* arg)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", root, rel);

    DIR* dir = opendir(path);
    if (!dir)
        return;

    struct dirent* e;
    while ((e = readdir(dir))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;

        char child_rel[PATH_MAX];
        char child[PATH_MAX];
        if (rel[0])
            snprintf(child_rel, sizeof(child_rel), "%s/%s", rel, e->d_name);
        else
            snprintf(child_rel, sizeof(child_rel), "%s", e->d_name);
        snprintf(child, sizeof(child), "%s/%s", root, child_rel);

        size_t len = strlen(child);
        if (!strncmp(child, b->store_dir, len) &&
            (b->store_dir[len] == '\0' || b->store_dir[len] == '/'))
            continue;

        struct stat st;
        if (lstat(child, &st) < 0)
            continue;

        if (S_ISDIR(st.st_mode) && depth < MAX_DEPTH)
            Walk(b, root, child_rel, depth + 1, handler, arg);
        else if (S_ISREG(st.st_mode))
            handler(b, child_rel, arg);
    }
    closedir(dir);
}

static void SaveDiff(Backup* b, const char* tmp, const char* rel)
{
    char diff_path[PATH_MAX];
    snprintf(diff_path, sizeof(diff_path), "%s/samples/%d/%s.diff", b->store_dir, b->sample + 1, rel);
    MakeParentDirs(diff_path);
    rename(tmp, diff_path);
}

static void CheckFile(Backup* b, const char* rel, void* arg)
{
    int* changed = arg;
    char file[PATH_MAX], mirror[PATH_MAX], tmp[PATH_MAX];
    snprintf(file, sizeof(file), "%s/%s", b->watch_dir, rel);
    snprintf(mirror, sizeof(mirror), "%s/cur/%s", b->store_dir, rel);
    snprintf(tmp, sizeof(tmp), "%s/tmp.diff", b->store_dir);

    struct stat fst, mst;
    int has_mirror = stat(mirror, &mst) == 0;
    if (has_mirror && stat(file, &fst) == 0 && fst.st_size == mst.st_size &&
        MtimeNs(&fst) < MtimeNs(&mst))
        return;

    if (!IsTextFile(file))
        return;

    char* argv[] = {"diff", "-u", has_mirror ? mirror : "/dev/null", file, NULL};
    if (RunCommand(argv, tmp) != 1) {
        unlink(tmp);
        return;
    }

    SaveDiff(b, tmp, rel);
    CopyFile(file, mirror);
    (*changed)++;
}

static void CheckDeleted(Backup* b, const char* rel, void* arg)
{
    int* changed = arg;
    char file[PATH_MAX], mirror[PATH_MAX], tmp[PATH_MAX];
    snprintf(file, sizeof(file), "%s/%s", b->watch_dir, rel);
    snprintf(mirror, sizeof(mirror), "%s/cur/%s", b->store_dir, rel);
    snprintf(tmp, sizeof(tmp), "%s/tmp.diff", b->store_dir);

    struct stat st;
    if (lstat(file, &st) == 0 && S_ISREG(st.st_mode))
        return;

    char* argv[] = {"diff", "-u", mirror, "/dev/null", NULL};
    if (RunCommand(argv, tmp) == 1) {
        SaveDiff(b, tmp, rel);
        (*changed)++;
    } else {
        unlink(tmp);
    }
    unlink(mirror);
}

static void CopyInitial(Backup* b, const char* rel, void* arg)
{
    (void)arg;
    char file[PATH_MAX], dst[PATH_MAX];
    snprintf(file, sizeof(file), "%s/%s", b->watch_dir, rel);
    if (!IsTextFile(file))
        return;

    snprintf(dst, sizeof(dst), "%s/base/%s", b->store_dir, rel);
    CopyFile(file, dst);
    snprintf(dst, sizeof(dst), "%s/cur/%s", b->store_dir, rel);
    CopyFile(file, dst);
}

int BackupInit(Backup* b, const char* watch_dir, const char* data_dir, int pid)
{
    memset(b, 0, sizeof(*b));
    snprintf(b->watch_dir, sizeof(b->watch_dir), "%s", watch_dir);
    snprintf(b->store_dir, sizeof(b->store_dir), "%s/pid%d_%ld", data_dir, pid, (long)time(NULL));

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/samples/", b->store_dir);
    if (MakeParentDirs(path) < 0)
        return -1;
    snprintf(path, sizeof(path), "%s/cur/", b->store_dir);
    MakeParentDirs(path);

    Walk(b, b->watch_dir, "", 0, CopyInitial, NULL);
    return 0;
}

int BackupSample(Backup* b)
{
    int changed = 0;
    Walk(b, b->watch_dir, "", 0, CheckFile, &changed);

    char cur[PATH_MAX];
    snprintf(cur, sizeof(cur), "%s/cur", b->store_dir);
    Walk(b, cur, "", 0, CheckDeleted, &changed);

    if (changed == 0)
        return 0;

    b->sample++;
    char log_path[PATH_MAX], now[64];
    snprintf(log_path, sizeof(log_path), "%s/samples.log", b->store_dir);
    TimeString(now, sizeof(now));

    FILE* log = fopen(log_path, "a");
    if (log) {
        fprintf(log, "%d  %s  files changed: %d\n", b->sample, now, changed);
        fclose(log);
    }
    return changed;
}

typedef struct {
    const char* root;
    FILE* out;
} PrintArg;

static void CatFile(Backup* b, const char* rel, void* arg)
{
    (void)b;
    PrintArg* p = arg;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", p->root, rel);

    FILE* f = fopen(path, "r");
    if (!f)
        return;
    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '+' && strncmp(line, "+++", 3))
            fprintf(p->out, "\033[32m%s\033[0m", line);
        else if (line[0] == '-' && strncmp(line, "---", 3))
            fprintf(p->out, "\033[31m%s\033[0m", line);
        else
            fputs(line, p->out);
    }
    fclose(f);
}

void BackupPrint(const Backup* b, int from, int to, FILE* out)
{
    if (from < 1)
        from = 1;
    if (to > b->sample)
        to = b->sample;
    if (from > to) {
        fprintf(out, "no samples yet\n");
        return;
    }

    for (int s = from; s <= to; s++) {
        char root[PATH_MAX];
        snprintf(root, sizeof(root), "%s/samples/%d", b->store_dir, s);
        fprintf(out, "===== sample %d =====\n", s);
        PrintArg arg = {root, out};
        Walk((Backup*)b, root, "", 0, CatFile, &arg);
    }
}

void BackupList(const Backup* b, FILE* out)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/samples.log", b->store_dir);
    FILE* f = fopen(path, "r");
    if (!f) {
        fprintf(out, "no samples yet\n");
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), f))
        fputs(line, out);
    fclose(f);
}

typedef struct {
    const char* root;
    const char* dst;
} RestoreArg;

static void CopyToRestore(Backup* b, const char* rel, void* arg)
{
    (void)b;
    RestoreArg* r = arg;
    char src[PATH_MAX], dst[PATH_MAX];
    snprintf(src, sizeof(src), "%s/%s", r->root, rel);
    snprintf(dst, sizeof(dst), "%s/%s", r->dst, rel);
    CopyFile(src, dst);
}

static void RestoreDeleted(FILE* diff, const char* target)
{
    MakeParentDirs(target);
    FILE* out = fopen(target, "w");
    if (!out)
        return;

    char line[4096];
    int in_hunk = 0, pending_newline = 0;
    while (fgets(line, sizeof(line), diff)) {
        if (!strncmp(line, "@@", 2)) {
            in_hunk = 1;
        } else if (in_hunk && line[0] == '-') {
            if (pending_newline)
                fputc('\n', out);
            size_t len = strlen(line);
            pending_newline = len > 1 && line[len - 1] == '\n';
            fwrite(line + 1, 1, len - 1 - pending_newline, out);
        } else if (in_hunk && line[0] == '\\') {
            pending_newline = 0;
        }
    }
    if (pending_newline)
        fputc('\n', out);
    fclose(out);
}

static void ReversePatch(Backup* b, const char* rel, void* arg)
{
    (void)b;
    RestoreArg* r = arg;
    char diff[PATH_MAX], target[PATH_MAX];
    snprintf(diff, sizeof(diff), "%s/%s", r->root, rel);
    snprintf(target, sizeof(target), "%s/%.*s", r->dst, (int)(strlen(rel) - 5), rel);

    FILE* f = fopen(diff, "r");
    if (!f)
        return;
    char old_name[PATH_MAX + 8] = {0}, new_name[PATH_MAX + 8] = {0};
    if (!fgets(old_name, sizeof(old_name), f) || !fgets(new_name, sizeof(new_name), f)) {
        fclose(f);
        return;
    }

    if (!strncmp(old_name, "--- /dev/null", 13)) {
        unlink(target);
    } else if (!strncmp(new_name, "+++ /dev/null", 13)) {
        RestoreDeleted(f, target);
    } else {
        char* argv[] = {"patch", "-R", "-s", "-f", target, diff, NULL};
        if (RunCommand(argv, NULL) != 0)
            fprintf(stderr, "patch failed for %s\n", target);
    }
    fclose(f);
}

int BackupRestore(const Backup* b, int sample, const char* dst_dir)
{
    if (sample < 0 || sample > b->sample)
        return -1;

    char cur[PATH_MAX];
    snprintf(cur, sizeof(cur), "%s/cur", b->store_dir);
    RestoreArg r = {cur, dst_dir};
    Walk((Backup*)b, cur, "", 0, CopyToRestore, &r);

    for (int s = b->sample; s > sample; s--) {
        char root[PATH_MAX];
        snprintf(root, sizeof(root), "%s/samples/%d", b->store_dir, s);
        r.root = root;
        Walk((Backup*)b, root, "", 0, ReversePatch, &r);
    }
    return 0;
}
