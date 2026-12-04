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
    NUM_CMD            ,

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
    int (*send_text  )(sys_v_queue_t* self, const char *text  , int is_last_msg);
    int (*send_file  )(sys_v_queue_t* self, int         ans_fd, int is_last_msg);
    int (*get_command)(sys_v_queue_t* self, command_t  *command);
} sys_v_queue_ops;

struct sys_v_queue {
    int msqid;
    int msg_fd;

    sys_v_queue_ops sys_v_queue_ops;
};

int send_file  (sys_v_queue_t* self, int ans_fd, int is_last_msg);
int get_command(sys_v_queue_t* self, command_t *command);
int send_text  (sys_v_queue_t* self, const char *text, int is_last_msg);

static sys_v_queue_ops default_sys_v_queue_ops = {
    .send_text    = send_text,
    .send_file    = send_file,
    .get_command  = get_command,
};

sys_v_queue_t *create_sys_v_queue();
void           destroy_sys_v_queue(sys_v_queue_t *sys_v_queue);

#endif
