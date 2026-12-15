#define _GNU_SOURCE
#include "monitor.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include "util.h"

/* только создание, изменение, удаление и переименование файлов в каталоге */
#define WATCH_MASK (IN_MODIFY | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | \
                    IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF)

struct names {
    char **v;
    int n, cap;
};

static void names_add(struct names *s, const char *name)
{
    for (int i = 0; i < s->n; i++)
        if (strcmp(s->v[i], name) == 0)
            return;
    if (s->n == s->cap) {
        int cap = s->cap ? s->cap * 2 : 16;
        char **v = realloc(s->v, cap * sizeof(*v));
        if (v == NULL)
            return;
        s->v = v;
        s->cap = cap;
    }
    s->v[s->n] = strdup(name);
    if (s->v[s->n] != NULL)
        s->n++;
}

static void names_free(struct names *s)
{
    for (int i = 0; i < s->n; i++)
        free(s->v[i]);
    free(s->v);
    s->v = NULL;
    s->n = s->cap = 0;
}

static void add_dir_entries(struct names *s, const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;

    if (d == NULL)
        return;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
            names_add(s, e->d_name);
    }
    closedir(d);
}

static int is_regular(const char *path, off_t *size)
{
    struct stat st;

    if (lstat(path, &st) < 0 || !S_ISREG(st.st_mode))
        return 0;
    if (size)
        *size = st.st_size;
    return 1;
}

int monitor_init(struct monitor *m, const char *root)
{
    memset(m, 0, sizeof(*m));
    snprintf(m->root, sizeof(m->root), "%s", root);
    m->wd = -1;
    m->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    return m->inotify_fd < 0 ? -1 : 0;
}

void monitor_close(struct monitor *m)
{
    if (m->inotify_fd >= 0)
        close(m->inotify_fd);
    m->inotify_fd = -1;
}

static void stop_watch(struct monitor *m)
{
    if (m->wd >= 0)
        inotify_rm_watch(m->inotify_fd, m->wd);
    m->wd = -1;
    m->alive = 0;
}

/* Начать следить за процессом pid: прочитать /proc, сделать полный бэкап. */
int monitor_attach(struct monitor *m, pid_t pid, int out_fd)
{
    char path[PATH_MAX], cwd[PATH_MAX], comm[64] = "?";
    char base[PATH_MAX + 8], last[PATH_MAX + 8], diffs[PATH_MAX + 8];
    ssize_t len;
    int fd, wd, copied = 0;
    struct names files = { 0 };

    snprintf(path, sizeof(path), "/proc/%d/cwd", pid);
    len = readlink(path, cwd, sizeof(cwd) - 1);
    if (len < 0) {
        dprintf(out_fd, "не могу прочитать %s: %s\n", path, strerror(errno));
        return -1;
    }
    cwd[len] = '\0';

    snprintf(path, sizeof(path), "/proc/%d/comm", pid);
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        len = read(fd, comm, sizeof(comm) - 1);
        if (len > 0)
            comm[len - 1] = '\0';   /* там имя и '\n' */
        close(fd);
    }

    /* watch ставим до копирования: всё, что изменится во время копирования, попадёт в семпл */
    wd = inotify_add_watch(m->inotify_fd, cwd, WATCH_MASK);
    if (wd < 0) {
        dprintf(out_fd, "inotify_add_watch %s: %s\n", cwd, strerror(errno));
        return -1;
    }
    if (m->wd >= 0 && m->wd != wd)
        inotify_rm_watch(m->inotify_fd, m->wd);

    m->pid = pid;
    m->wd = wd;
    m->alive = 1;
    m->samples = 0;
    snprintf(m->cwd, sizeof(m->cwd), "%s", cwd);
    snprintf(m->comm, sizeof(m->comm), "%s", comm);
    if (snprintf(m->dir, sizeof(m->dir), "%s/pid_%d", m->root, pid) >= (int)sizeof(m->dir)) {
        dprintf(out_fd, "слишком длинный путь к каталогу бэкапов\n");
        stop_watch(m);
        return -1;
    }

    snprintf(base, sizeof(base), "%s/base", m->dir);
    snprintf(last, sizeof(last), "%s/last", m->dir);
    snprintf(diffs, sizeof(diffs), "%s/diffs", m->dir);
    remove_tree(m->dir);
    if (mkdir(m->dir, 0755) < 0 || mkdir(base, 0755) < 0 ||
        mkdir(last, 0755) < 0 || mkdir(diffs, 0755) < 0) {
        dprintf(out_fd, "не могу создать %s: %s\n", m->dir, strerror(errno));
        stop_watch(m);
        return -1;
    }

    /* первый раз - полный бэкап всех регулярных текстовых файлов */
    add_dir_entries(&files, cwd);
    for (int i = 0; i < files.n; i++) {
        char src[PATH_MAX * 2], dst[PATH_MAX * 2];

        snprintf(src, sizeof(src), "%s/%s", cwd, files.v[i]);
        if (!is_regular(src, NULL) || !is_text_file(src))
            continue;
        snprintf(dst, sizeof(dst), "%s/%s", base, files.v[i]);
        if (copy_file(src, dst) == 0) {
            snprintf(dst, sizeof(dst), "%s/%s", last, files.v[i]);
            copy_file(src, dst);
            copied++;
        }
    }
    names_free(&files);

    dprintf(out_fd, "слежу за pid %d (%s), каталог %s\n", pid, m->comm, m->cwd);
    dprintf(out_fd, "полный бэкап в %s, файлов: %d\n", base, copied);
    return 0;
}

/* Забрать все накопившиеся события inotify. Возвращает 1, если каталог пропал. */
static int read_events(struct monitor *m, struct names *changed)
{
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    int gone = 0;

    for (;;) {
        ssize_t len = read(m->inotify_fd, buf, sizeof(buf));
        if (len < 0 && errno == EINTR)
            continue;
        if (len <= 0)
            break;      /* EAGAIN - событий больше нет */

        for (char *p = buf; p < buf + len;) {
            struct inotify_event *e = (struct inotify_event *)p;

            if (e->mask & IN_Q_OVERFLOW) {
                /* очередь переполнилась, события потеряны: пересматриваем всё */
                add_dir_entries(changed, m->cwd);
                char last[PATH_MAX + 8];
                snprintf(last, sizeof(last), "%s/last", m->dir);
                add_dir_entries(changed, last);
            } else if (e->wd == m->wd) {
                if (e->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED))
                    gone = 1;
                else if (e->len > 0)
                    names_add(changed, e->name);
            }
            p += sizeof(struct inotify_event) + e->len;
        }
    }
    return gone;
}

/* Один семпл: для каждого изменившегося файла дописываем diff -u в общий файл семпла. */
static void save_sample(struct monitor *m, const struct names *changed)
{
    char tmp[PATH_MAX + 16], when[64];
    int fd, nfiles = 0;

    snprintf(tmp, sizeof(tmp), "%s/diffs/.tmp", m->dir);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        log_msg("open %s: %s", tmp, strerror(errno));
        return;
    }
    format_time(when, sizeof(when));
    dprintf(fd, "# sample %d, %s, pid %d, %s\n", m->samples + 1, when, m->pid, m->cwd);

    for (int i = 0; i < changed->n; i++) {
        const char *name = changed->v[i];
        char cur[PATH_MAX * 2], old[PATH_MAX * 2], snap[PATH_MAX + 16];
        char la[PATH_MAX], lb[PATH_MAX];
        off_t size = 0;
        int had, is_text, rc;

        snprintf(cur, sizeof(cur), "%s/%s", m->cwd, name);
        snprintf(old, sizeof(old), "%s/last/%s", m->dir, name);
        snprintf(snap, sizeof(snap), "%s/snap.tmp", m->dir);

        had = access(old, F_OK) == 0;
        is_text = is_regular(cur, &size) && (is_text_file(cur) || (size == 0 && had));
        if (!is_text && !had)
            continue;   /* не текстовый и раньше не отслеживался */

        /*
         * Сравниваем не сам файл, а его копию: если процесс допишет файл
         * между diff и копированием, last/ разошёлся бы с историей диффов.
         */
        if (is_text && copy_file(cur, snap) < 0)
            continue;

        snprintf(la, sizeof(la), "a/%s", name);
        snprintf(lb, sizeof(lb), "b/%s", name);
        char *argv[] = { "diff", "-u", "--label", la, "--label", lb,
                         had ? old : "/dev/null", is_text ? snap : "/dev/null", NULL };
        rc = run_prog(argv, fd);
        if (rc == 1)
            nfiles++;
        else if (rc != 0)
            log_msg("diff для %s завершился с кодом %d", name, rc);

        if (is_text)
            rename(snap, old);
        else
            unlink(old);    /* файл удалён или перестал быть текстовым */
    }
    close(fd);

    if (nfiles == 0) {
        unlink(tmp);
        return;
    }
    m->samples++;
    char dst[PATH_MAX + 32];
    snprintf(dst, sizeof(dst), "%s/diffs/%06d.diff", m->dir, m->samples);
    rename(tmp, dst);
    log_msg("sample %d: изменено файлов: %d", m->samples, nfiles);
}

void monitor_sample(struct monitor *m)
{
    struct names changed = { 0 };
    int gone;

    if (!m->alive)
        return;

    gone = read_events(m, &changed);
    if (changed.n > 0)
        save_sample(m, &changed);
    names_free(&changed);

    if (gone) {
        log_msg("каталог %s удалён или перемещён, наблюдение остановлено", m->cwd);
        stop_watch(m);
    } else if (kill(m->pid, 0) < 0 && errno == ESRCH) {
        log_msg("процесс %d завершился, наблюдение остановлено", m->pid);
        stop_watch(m);
    }
}

void monitor_status(const struct monitor *m, int period_ms, int out_fd)
{
    dprintf(out_fd, "pid:      %d (%s)%s\n", m->pid, m->comm,
            m->alive ? "" : " - не наблюдается");
    dprintf(out_fd, "каталог:  %s\n", m->cwd);
    dprintf(out_fd, "период:   %d мс\n", period_ms);
    dprintf(out_fd, "семплов:  %d\n", m->samples);
    dprintf(out_fd, "бэкап:    %s\n", m->dir);
}

static int cat_file(const char *path, int out_fd)
{
    char buf[8192];
    int fd = open(path, O_RDONLY | O_CLOEXEC);

    if (fd < 0)
        return -1;
    for (;;) {
        ssize_t r = read(fd, buf, sizeof(buf));
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0 || write_all(out_fd, buf, r) < 0)
            break;
    }
    close(fd);
    return 0;
}

/* Последние k диффов, от старого к новому. */
int monitor_print_diffs(const struct monitor *m, int k, int out_fd)
{
    if (m->samples == 0) {
        dprintf(out_fd, "диффов пока нет\n");
        return 0;
    }
    if (k > m->samples)
        k = m->samples;
    for (int i = m->samples - k + 1; i <= m->samples; i++) {
        char path[PATH_MAX + 32];
        snprintf(path, sizeof(path), "%s/diffs/%06d.diff", m->dir, i);
        cat_file(path, out_fd);
    }
    return 0;
}

/* Состояние после семпла k: копируем base/ и по очереди накатываем диффы 1..k. */
int monitor_restore(const struct monitor *m, int k, const char *dest, int out_fd)
{
    char base[PATH_MAX + 8];
    struct names files = { 0 };

    if (k < 0 || k > m->samples) {
        dprintf(out_fd, "номер семпла должен быть от 0 до %d\n", m->samples);
        return -1;
    }
    if (dest[0] != '/') {
        dprintf(out_fd, "нужен абсолютный путь\n");
        return -1;
    }
    if (mkdir(dest, 0755) < 0) {
        dprintf(out_fd, "mkdir %s: %s (каталог должен не существовать)\n", dest, strerror(errno));
        return -1;
    }

    snprintf(base, sizeof(base), "%s/base", m->dir);
    add_dir_entries(&files, base);
    for (int i = 0; i < files.n; i++) {
        char src[PATH_MAX * 2], dst[PATH_MAX * 2];
        snprintf(src, sizeof(src), "%s/%s", base, files.v[i]);
        snprintf(dst, sizeof(dst), "%s/%s", dest, files.v[i]);
        copy_file(src, dst);
    }
    names_free(&files);

    for (int i = 1; i <= k; i++) {
        char diff[PATH_MAX + 32];
        snprintf(diff, sizeof(diff), "%s/diffs/%06d.diff", m->dir, i);
        /* -E удаляет файлы, ставшие пустыми: так восстанавливаются удаления */
        char *argv[] = { "patch", "-s", "-p1", "-E", "--batch", "--no-backup-if-mismatch",
                         "-d", (char *)dest, "-i", diff, NULL };
        if (run_prog(argv, -1) != 0) {
            dprintf(out_fd, "patch не смог применить %s\n", diff);
            return -1;
        }
    }
    dprintf(out_fd, "состояние после семпла %d восстановлено в %s\n", k, dest);
    return 0;
}
