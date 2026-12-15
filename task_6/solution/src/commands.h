#ifndef COMMANDS_H
#define COMMANDS_H

#include "monitor.h"

/* Выполняет одну команду, ответ пишет в out_fd. Возвращает 1 на quit. */
int handle_command(char *line, struct monitor *m, int *period_ms, int out_fd);

#endif
