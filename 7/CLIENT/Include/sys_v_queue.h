#ifndef SYS_V_QUEUE_H_
#define SYS_V_QUEUE_H_ 

#include <unistd.h>

typedef enum {
    REGISTER         = 1,
} command_name_t;

#define MAX_PATH_SIZE 1024

typedef struct{
    long mtype;
    char rx_path[MAX_PATH_SIZE];
    char tx_path[MAX_PATH_SIZE];

    pid_t pid;
} server_cmd_t;

typedef struct{
    long mtype; // = pid + 1
    int  is_success;
} server_ans_t;


typedef struct sys_v_queue sys_v_queue_t;

typedef struct{
    int (*send_cmd)(sys_v_queue_t* self, server_cmd_t *);
    int (*get_ans )(sys_v_queue_t* self, server_ans_t *);
} sys_v_queue_ops;

struct sys_v_queue {
    int msqid;
    int msg_fd;

    sys_v_queue_ops sys_v_queue_ops;
};

int send_cmd(sys_v_queue_t* self, server_cmd_t *server_cmd);
int get_ans (sys_v_queue_t* self, server_ans_t *server_ans);


static const sys_v_queue_ops default_sys_v_queue_ops = {
    .send_cmd    = send_cmd,
    .get_ans     = get_ans,
};

int register_on_server(char *tx_path, char *mx_path);

sys_v_queue_t *connect_sys_v_queue();
void           exit_sys_v_queue(sys_v_queue_t* sys_v_queue);

#endif
