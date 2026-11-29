#ifndef LINUX_CMD_H
#define LINUX_CMD_H

#include <sys/types.h>

int createPipe( int* fd);
int dupFd2( int dst, int src);
int execFromPipe( const char* fileName, char* const* args);

pid_t forkProc(void);

/* Returns the child PID or -1. On success, the caller closes *stdoutFd and waits. */
pid_t spawnCommandWithStdout(int cwdFd, char *const argv[], int *stdoutFd);


#endif /* LINUX_CMD_H */
