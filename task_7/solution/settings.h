#ifndef SETTINGS_H
#define SETTINGS_H

#define SOCKET_CONNECTION_PATH "/tmp/clientServer.sock"
#define MAX_CLIENTS 64

typedef enum {
    M_CLIENT,
    M_SERVER
} Mode_t;
typedef struct{
    const char *name;
    Mode_t type;
    int (*run)(void);
} ModeDescription_t;

#endif /* SETTINGS_H */
