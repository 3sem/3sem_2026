#ifndef SYS_V_QUEUE_H_
#define SYS_V_QUEUE_H_ 

#include <stdio.h>

typedef enum {
    CMD_FINISH      = 1,
    CMD_GET_INFO    = 2,
    CMD_NEW_PID     = 3,
    CMD_NEW_PERIOD  = 4,
    CMD_LAST        = 5,
    CMD_HIST        = 6,
    CMD_BACK        = 7,

    daemon_ANS       = 10,
} command_name_t;

#define MAX_MSG_SIZE 1024

typedef struct{
    long mtype;
    char is_last;
    char msg[MAX_MSG_SIZE];
} daemon_ans_t;

typedef struct{
    long mtype;
    int  num;
} command_t;

typedef struct sys_v_queue sys_v_queue_t;

typedef struct{
    int (*send_command)(sys_v_queue_t* self, command_t *comand);
    int (*get_ans     )(sys_v_queue_t* self, daemon_ans_t *ans);
} sys_v_queue_ops;

struct sys_v_queue {
    int msqid;

    sys_v_queue_ops sys_v_queue_ops;
};

int send_command(sys_v_queue_t* self, command_t *comand);
int get_ans     (sys_v_queue_t* self, daemon_ans_t *ans);

static sys_v_queue_ops default_sys_v_queue_ops = {
    .send_command = send_command,
    .get_ans      = get_ans     ,
};

sys_v_queue_t *connect_sys_v_queue();
void           exit_sys_v_queue(sys_v_queue_t* sys_v_queue);

#endif
