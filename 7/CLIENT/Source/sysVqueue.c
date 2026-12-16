#include "sys_v_queue.h"

#include <sys/msg.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>

int send_cmd(sys_v_queue_t* self, server_cmd_t *server_cmd){
    if (!self || !server_cmd) return 1;

    size_t payload_size  = sizeof(server_cmd_t) - sizeof(long);
    if (msgsnd(self->msqid, server_cmd, payload_size, 0) < 0){
        fprintf(stderr, "msgsend error\n");
        return 1;
    }

    return 0;
}

int get_ans (sys_v_queue_t* self, server_ans_t *server_ans){
    if (!self || !server_ans) return 1;

    size_t payload_size = sizeof(server_ans_t) - sizeof(long);

    if (msgrcv(self->msqid, server_ans, payload_size, getpid() + 1, 0) < 0) {
        perror("msgrcv");
        return 1;
    }

    return 0;
}

int register_on_server(char *tx_path, char *rx_path){
    if (!tx_path || !rx_path) return 1;

    sys_v_queue_t *sys_v_queue;
    if ((sys_v_queue = connect_sys_v_queue()) == NULL) return 1;

    server_cmd_t server_cmd = {0};
    server_ans_t server_ans;

    server_cmd.mtype = REGISTER;
    server_cmd.pid   = getpid();

    strncpy(server_cmd.tx_path, tx_path, MAX_PATH_SIZE);
    strncpy(server_cmd.rx_path, rx_path, MAX_PATH_SIZE);

    server_cmd.tx_path[MAX_PATH_SIZE - 1] = '\0';
    server_cmd.rx_path[MAX_PATH_SIZE - 1] = '\0';

    if (send_cmd(sys_v_queue, &server_cmd)) {exit_sys_v_queue(sys_v_queue); return 1;}
    if (get_ans (sys_v_queue, &server_ans)) {exit_sys_v_queue(sys_v_queue); return 1;}

    exit_sys_v_queue(sys_v_queue);

    return !server_ans.is_success;
}

sys_v_queue_t *connect_sys_v_queue(){
    sys_v_queue_t* sys_v_queue = calloc(1, sizeof(sys_v_queue_t));
    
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