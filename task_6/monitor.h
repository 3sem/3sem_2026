#ifndef MONITOR_H
#define MONITOR_H
#include <signal.h>
extern volatile sig_atomic_t running;
extern long pid, period, number;
long parse(const char* s);
int snapshot(long target, const char* name);
int sample(void);
void command(char* line);
#endif
