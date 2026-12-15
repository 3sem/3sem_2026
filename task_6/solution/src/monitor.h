#ifndef MONITOR_H
#define MONITOR_H

#include <limits.h>
#include <sys/types.h>

/*
 * Бэкап одного процесса лежит в <root>/pid_<pid>/:
 *   base/   полная копия текстовых файлов при первом обращении
 *   last/   последнее сохранённое состояние, с ним сравниваем
 *   diffs/  000001.diff, 000002.diff, ... - по файлу на семпл с изменениями
 */
struct monitor {
    char root[PATH_MAX];
    char dir[PATH_MAX];
    char cwd[PATH_MAX];
    char comm[64];
    pid_t pid;
    int alive;          /* процесс жив и его каталог под наблюдением */
    int samples;        /* сколько диффов сохранено */
    int inotify_fd;
    int wd;
};

int monitor_init(struct monitor *m, const char *root);
int monitor_attach(struct monitor *m, pid_t pid, int out_fd);
void monitor_sample(struct monitor *m);
void monitor_close(struct monitor *m);

void monitor_status(const struct monitor *m, int period_ms, int out_fd);
int monitor_print_diffs(const struct monitor *m, int k, int out_fd);
int monitor_restore(const struct monitor *m, int k, const char *dest, int out_fd);

#endif
