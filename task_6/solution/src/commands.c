#define _GNU_SOURCE
#include "commands.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *help_text =
    "команды:\n"
    "  status                 что и куда бэкапим\n"
    "  period <мс>            сменить период семплирования\n"
    "  diff                   последний сохранённый дифф\n"
    "  history <k>            последние k диффов (за k семплов назад)\n"
    "  pid <pid>              следить за другим процессом\n"
    "  restore <k> <каталог>  восстановить файлы на момент семпла k (0 - полный бэкап)\n"
    "  quit                   остановить программу\n";

static int parse_int(const char *s, int *out)
{
    char *end;
    long v;

    if (s == NULL)
        return -1;
    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || *end != '\0' || v < 0 || v > 1000000000)
        return -1;
    *out = (int)v;
    return 0;
}

int handle_command(char *line, struct monitor *m, int *period_ms, int out_fd)
{
    char *save = NULL;
    char *cmd = strtok_r(line, " \t\r", &save);
    char *arg1 = strtok_r(NULL, " \t\r", &save);
    char *arg2 = strtok_r(NULL, " \t\r", &save);
    int v;

    if (cmd == NULL)
        return 0;

    if (strcmp(cmd, "help") == 0) {
        dprintf(out_fd, "%s", help_text);
    } else if (strcmp(cmd, "status") == 0) {
        monitor_status(m, *period_ms, out_fd);
    } else if (strcmp(cmd, "period") == 0) {
        if (parse_int(arg1, &v) < 0 || v < 10) {
            dprintf(out_fd, "использование: period <мс>, не меньше 10\n");
        } else {
            *period_ms = v;
            dprintf(out_fd, "период: %d мс\n", v);
        }
    } else if (strcmp(cmd, "diff") == 0) {
        monitor_print_diffs(m, 1, out_fd);
    } else if (strcmp(cmd, "history") == 0) {
        if (parse_int(arg1, &v) < 0 || v == 0)
            dprintf(out_fd, "использование: history <k>, k > 0\n");
        else
            monitor_print_diffs(m, v, out_fd);
    } else if (strcmp(cmd, "pid") == 0) {
        if (parse_int(arg1, &v) < 0 || v == 0)
            dprintf(out_fd, "использование: pid <pid>\n");
        else
            monitor_attach(m, v, out_fd);
    } else if (strcmp(cmd, "restore") == 0) {
        if (parse_int(arg1, &v) < 0 || arg2 == NULL)
            dprintf(out_fd, "использование: restore <k> <каталог>\n");
        else
            monitor_restore(m, v, arg2, out_fd);
    } else if (strcmp(cmd, "quit") == 0) {
        dprintf(out_fd, "останавливаюсь\n");
        return 1;
    } else {
        dprintf(out_fd, "неизвестная команда '%s', список: help\n", cmd);
    }
    return 0;
}
