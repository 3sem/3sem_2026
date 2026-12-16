#ifndef SIGNALS_H_
#define SIGNALS_H_

#include <signal.h>

int initialize_signals();
void shutdown_signals(int signal_fd);

#endif