#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <sys/types.h>

int flagsHandle(int argc, char *argv[], bool *daemonMode,
                const char **pidText, const char **socketPath, const char **command);
int parsePid(const char *text, pid_t *pid);

#endif /* UI_H */
