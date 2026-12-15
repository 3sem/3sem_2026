#ifndef SETTINGS_H
#define SETTINGS_H

#ifndef SOCKET_CONNECTION_PATH
#define SOCKET_CONNECTION_PATH "/tmp/clientServer.sock"
#endif
#define MAX_CLIENTS 64
#define WORKER_COUNT 4
#define SEND_TIMEOUT_MS 30000
#define DOWNLOAD_DIRECTORY "downloads"

typedef enum {
    M_CLIENT,
    M_SERVER
} Mode_t;
typedef struct{
    const char *name;
    Mode_t type;
    int (*run)(void);
} ModeDescription_t;

#endif
