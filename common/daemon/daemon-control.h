#ifndef DAEMON_CONTROL_H
#define DAEMON_CONTROL_H

int sendDaemonCommand(const char *socketPath, const char *command);

#endif /* DAEMON_CONTROL_H */
