#ifndef DAEMON_H
#define DAEMON_H

typedef int (*DaemonAction)(void *context);

int runDaemon(DaemonAction action, void *context); 

#endif /* DAEMON_H */