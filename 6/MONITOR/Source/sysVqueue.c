#include "sys_v_queue.h"
#include <sys/msg.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

int send_command(sys_v_queue_t* self, command_t *comand){
    if (!self || !comand){
        fprintf(stderr, "nullptr\n");
        return 1;
    }

    size_t payload_size  = sizeof(command_t) - sizeof(long);

    if (msgsnd(self->msqid, comand, payload_size, 0) < 0){
        fprintf(stderr, "msgsend error\n");
        return 1;
    }

    return 0;
}

int get_ans(sys_v_queue_t* self, daemon_ans_t *ans){
    if (!self || !ans){
        fprintf(stderr, "nullptr error\n");
        return 1;
    }

    size_t payload_size = sizeof(daemon_ans_t) - sizeof(long);

    do {
        if (msgrcv(self->msqid, ans, payload_size, daemon_ANS, 0) < 0) {
            perror("msgrcv");
            return 1;
        }

        printf("%s", ans->msg); 
    } while (!ans->is_last);

    return 0;
}

sys_v_queue_t *connect_sys_v_queue(){
    sys_v_queue_t* sys_v_queue = malloc(sizeof(sys_v_queue_t));
    
    if (!sys_v_queue){
        perror("Memory error");
        return NULL;    
    }

    key_t key    = ftok("/", 'M');
    int   msgflg = 0666;
    if ((sys_v_queue->msqid = msgget(key, msgflg )) < 0) {
        perror("msgget");
        return NULL;
    }

    sys_v_queue->sys_v_queue_ops = default_sys_v_queue_ops;
    return sys_v_queue;
}

void exit_sys_v_queue(sys_v_queue_t* sys_v_queue){
    free(sys_v_queue);
}