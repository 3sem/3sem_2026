#ifndef TRANSPORT_H
#define TRANSPORT_H

#include <sys/types.h>

#define MAX_MESSAGE 4096

void SetupSignals(void);
pid_t GetPartner(void);
void SetPartner(pid_t pid);
int SendMessage(const char* text);

#endif
