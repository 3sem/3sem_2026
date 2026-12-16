#include "backup.h"
#include "util.h"

#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_DEPTH 16

typedef void (*FileHandler)(Backup* backup, const char* rel_path, void* arg);

static void Walk(Backup* backup, const char* root, const char* rel_path, int depth,
                 FileHandler handler, void* arg)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", root, rel_path);

    DIR* dir = opendir(path);
    if (dir == NULL) {
        return;
    }

    struct dirent* entry = NULL;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        char child_rel[PATH_MAX];
        char child[PATH_MAX];
        if (rel_path[0] != '\0') {
            snprintf(child_rel, sizeof(child_rel), "%s/%s", rel_path, entry->d_name);
        } else {
            snprintf(child_rel, sizeof(child_rel), "%s", entry->d_name);
        }
        snprintf(child, sizeof(child), "%s/%s", root, child_rel);

        size_t len = strlen(child);
        if (strncmp(child, backup->store_dir, len) == 0 &&
            (backup->store_dir[len] == '\0' || backup->store_dir[len] == '/')) {
            continue;
        }

        struct stat entry_stat;
        if (lstat(child, &entry_stat) < 0) {
            continue;
        }

        if (S_ISDIR(entry_stat.st_mode) && depth < MAX_DEPTH) {
            Walk(backup, root, child_rel, depth + 1, handler, arg);
        } else if (S_ISREG(entry_stat.st_mode)) {
            handler(backup, child_rel, arg);
        }
    }
    closedir(dir);
}

static void SaveDiff(Backup* backup, const char* tmp_path, const char* rel_path)
{
    char diff_path[PATH_MAX];
    snprintf(diff_path, sizeof(diff_path), "%s/samples/%d/%s.diff",
             backup->store_dir, backup->sample + 1, rel_path);
    MakeParentDirs(diff_path);
    rename(tmp_path, diff_path);
}

static void CheckFile(Backup* backup, const char* rel_path, void* arg)
{
    int* changed = arg;
    char file_path[PATH_MAX];
    char mirror_path[PATH_MAX];
    char tmp_path[PATH_MAX];
    snprintf(file_path, sizeof(file_path), "%s/%s", backup->watch_dir, rel_path);
    snprintf(mirror_path, sizeof(mirror_path), "%s/cur/%s", backup->store_dir, rel_path);
    snprintf(tmp_path, sizeof(tmp_path), "%s/tmp.diff", backup->store_dir);

    struct stat file_stat;
    struct stat mirror_stat;
    int has_mirror = (stat(mirror_path, &mirror_stat) == 0);
    if (has_mirror && stat(file_path, &file_stat) == 0 &&
        file_stat.st_size == mirror_stat.st_size &&
        MtimeNs(&file_stat) < MtimeNs(&mirror_stat)) {
        return;
    }

    if (!IsTextFile(file_path)) {
        return;
    }

    char* diff_source = "/dev/null";
    if (has_mirror) {
        diff_source = mirror_path;
    }

    char* argv[] = {"diff", "-u", diff_source, file_path, NULL};
    if (RunCommand(argv, tmp_path) != 1) {
        unlink(tmp_path);
        return;
    }

    SaveDiff(backup, tmp_path, rel_path);
    CopyFile(file_path, mirror_path);
    (*changed)++;
}

static void CheckDeleted(Backup* backup, const char* rel_path, void* arg)
{
    int* changed = arg;
    char file_path[PATH_MAX];
    char mirror_path[PATH_MAX];
    char tmp_path[PATH_MAX];
    snprintf(file_path, sizeof(file_path), "%s/%s", backup->watch_dir, rel_path);
    snprintf(mirror_path, sizeof(mirror_path), "%s/cur/%s", backup->store_dir, rel_path);
    snprintf(tmp_path, sizeof(tmp_path), "%s/tmp.diff", backup->store_dir);

    struct stat file_stat;
    if (lstat(file_path, &file_stat) == 0 && S_ISREG(file_stat.st_mode)) {
        return;
    }

    char* argv[] = {"diff", "-u", mirror_path, "/dev/null", NULL};
    if (RunCommand(argv, tmp_path) == 1) {
        SaveDiff(backup, tmp_path, rel_path);
        (*changed)++;
    } else {
        unlink(tmp_path);
    }
    unlink(mirror_path);
}

static void CopyInitial(Backup* backup, const char* rel_path, void* arg)
{
    (void)arg;
    char file_path[PATH_MAX];
    char dst_path[PATH_MAX];
    snprintf(file_path, sizeof(file_path), "%s/%s", backup->watch_dir, rel_path);
    if (!IsTextFile(file_path)) {
        return;
    }

    snprintf(dst_path, sizeof(dst_path), "%s/base/%s", backup->store_dir, rel_path);
    CopyFile(file_path, dst_path);
    snprintf(dst_path, sizeof(dst_path), "%s/cur/%s", backup->store_dir, rel_path);
    CopyFile(file_path, dst_path);
}

int BackupInit(Backup* b, const char* watch_dir, const char* data_dir, int pid)
{
    memset(b, 0, sizeof(*b));
    snprintf(b->watch_dir, sizeof(b->watch_dir), "%s", watch_dir);
    snprintf(b->store_dir, sizeof(b->store_dir), "%s/pid%d_%ld", data_dir, pid, (long)time(NULL));

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/samples/", b->store_dir);
    if (MakeParentDirs(path) < 0) {
        return -1;
    }
    snprintf(path, sizeof(path), "%s/cur/", b->store_dir);
    if (MakeParentDirs(path) < 0) {
        return -1;
    }

    Walk(b, b->watch_dir, "", 0, CopyInitial, NULL);
    return 0;
}

int BackupSample(Backup* b)
{
    int changed = 0;
    Walk(b, b->watch_dir, "", 0, CheckFile, &changed);

    char cur_dir[PATH_MAX];
    snprintf(cur_dir, sizeof(cur_dir), "%s/cur", b->store_dir);
    Walk(b, cur_dir, "", 0, CheckDeleted, &changed);

    if (changed == 0) {
        return 0;
    }

    b->sample++;
    char log_path[PATH_MAX];
    char timestamp[64];
    snprintf(log_path, sizeof(log_path), "%s/samples.log", b->store_dir);
    TimeString(timestamp, sizeof(timestamp));

    FILE* log_file = fopen(log_path, "a");
    if (log_file != NULL) {
        fprintf(log_file, "%d  %s  files changed: %d\n", b->sample, timestamp, changed);
        fclose(log_file);
    }
    return changed;
}

typedef struct {
    const char* root;
    FILE* out;
} PrintArg;

static void CatFile(Backup* backup, const char* rel_path, void* arg)
{
    (void)backup;
    PrintArg* print_arg = arg;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", print_arg->root, rel_path);

    FILE* diff_file = fopen(path, "r");
    if (diff_file == NULL) {
        return;
    }
    char line[4096];
    while (fgets(line, sizeof(line), diff_file) != NULL) {
        if (line[0] == '+' && strncmp(line, "+++", 3) != 0) {
            fprintf(print_arg->out, "\033[32m%s\033[0m", line);
        } else if (line[0] == '-' && strncmp(line, "---", 3) != 0) {
            fprintf(print_arg->out, "\033[31m%s\033[0m", line);
        } else {
            fputs(line, print_arg->out);
        }
    }
    fclose(diff_file);
}

void BackupPrint(const Backup* b, int from, int to, FILE* out)
{
    if (from < 1) {
        from = 1;
    }
    if (to > b->sample) {
        to = b->sample;
    }
    if (from > to) {
        fprintf(out, "no samples yet\n");
        return;
    }

    for (int sample_index = from; sample_index <= to; sample_index++) {
        char root[PATH_MAX];
        snprintf(root, sizeof(root), "%s/samples/%d", b->store_dir, sample_index);
        fprintf(out, "===== sample %d =====\n", sample_index);
        PrintArg arg = {root, out};
        Walk((Backup*)b, root, "", 0, CatFile, &arg);
    }
}

void BackupList(const Backup* b, FILE* out)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/samples.log", b->store_dir);
    FILE* log_file = fopen(path, "r");
    if (log_file == NULL) {
        fprintf(out, "no samples yet\n");
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), log_file) != NULL) {
        fputs(line, out);
    }
    fclose(log_file);
}

typedef struct {
    const char* root;
    const char* dst;
} RestoreArg;

static void CopyToRestore(Backup* backup, const char* rel_path, void* arg)
{
    (void)backup;
    RestoreArg* restore_arg = arg;
    char src_path[PATH_MAX];
    char dst_path[PATH_MAX];
    snprintf(src_path, sizeof(src_path), "%s/%s", restore_arg->root, rel_path);
    snprintf(dst_path, sizeof(dst_path), "%s/%s", restore_arg->dst, rel_path);
    CopyFile(src_path, dst_path);
}

static void RestoreDeleted(FILE* diff_file, const char* target_path)
{
    MakeParentDirs(target_path);
    FILE* out_file = fopen(target_path, "w");
    if (out_file == NULL) {
        return;
    }

    char line[4096];
    int in_hunk = 0;
    int pending_newline = 0;
    while (fgets(line, sizeof(line), diff_file) != NULL) {
        if (strncmp(line, "@@", 2) == 0) {
            in_hunk = 1;
        } else if (in_hunk && line[0] == '-') {
            if (pending_newline) {
                fputc('\n', out_file);
            }
            size_t len = strlen(line);
            pending_newline = (len > 1 && line[len - 1] == '\n');
            fwrite(line + 1, 1, len - 1 - (size_t)pending_newline, out_file);
        } else if (in_hunk && line[0] == '\\') {
            pending_newline = 0;
        }
    }
    if (pending_newline) {
        fputc('\n', out_file);
    }
    fclose(out_file);
}

static void ReversePatch(Backup* backup, const char* rel_path, void* arg)
{
    (void)backup;
    RestoreArg* restore_arg = arg;
    char diff_path[PATH_MAX];
    char target_path[PATH_MAX];
    snprintf(diff_path, sizeof(diff_path), "%s/%s", restore_arg->root, rel_path);
    snprintf(target_path, sizeof(target_path), "%s/%.*s",
             restore_arg->dst, (int)(strlen(rel_path) - 5), rel_path);

    FILE* diff_file = fopen(diff_path, "r");
    if (diff_file == NULL) {
        return;
    }

    char old_name[PATH_MAX + 8] = {0};
    char new_name[PATH_MAX + 8] = {0};
    if (fgets(old_name, sizeof(old_name), diff_file) == NULL ||
        fgets(new_name, sizeof(new_name), diff_file) == NULL) {
        fclose(diff_file);
        return;
    }

    if (strncmp(old_name, "--- /dev/null", 13) == 0) {
        unlink(target_path);
        RemoveEmptyParents(target_path, restore_arg->dst);
    } else if (strncmp(new_name, "+++ /dev/null", 13) == 0) {
        RestoreDeleted(diff_file, target_path);
    } else {
        char* argv[] = {"patch", "-R", "-s", "-f", "-r", "/dev/null", target_path, diff_path, NULL};
        if (RunCommand(argv, NULL) != 0) {
            fprintf(stderr, "patch failed for %s\n", target_path);
        }
    }
    fclose(diff_file);
}

int BackupRestore(const Backup* b, int sample, const char* dst_dir)
{
    if (sample < 0 || sample > b->sample) {
        return -1;
    }

    if (dst_dir == NULL || dst_dir[0] == '\0' || strcmp(dst_dir, "/") == 0) {
        return -2;
    }

    if (EnsureDir(dst_dir) < 0) {
        return -2;
    }

    if (ClearDir(dst_dir) < 0) {
        return -2;
    }

    char cur_dir[PATH_MAX];
    snprintf(cur_dir, sizeof(cur_dir), "%s/cur", b->store_dir);
    RestoreArg restore_arg = {cur_dir, dst_dir};
    Walk((Backup*)b, cur_dir, "", 0, CopyToRestore, &restore_arg);

    for (int sample_index = b->sample; sample_index > sample; sample_index--) {
        char root[PATH_MAX];
        snprintf(root, sizeof(root), "%s/samples/%d", b->store_dir, sample_index);
        restore_arg.root = root;
        Walk((Backup*)b, root, "", 0, ReversePatch, &restore_arg);
    }
    return 0;
}