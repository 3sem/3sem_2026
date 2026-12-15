#include "sys_v_queue.h"
#include "FIFO.h"


#include <sys/msg.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

int get_cmd(sys_v_queue_t* self, server_cmd_t *server_cmd){
    if (!self || !server_cmd) return 1;

    size_t payload_size  = sizeof(server_cmd_t) - sizeof(long);
    if (msgrcv(self->msqid, server_cmd, payload_size, REGISTER, IPC_NOWAIT) < 0){
        if (errno == ENOMSG) {
            return 1;
        }

        fprintf(stderr, "msgsend error\n");
        return -1;
    }

    return 0;
}

int send_ans (sys_v_queue_t* self, server_ans_t *server_ans){
    if (!self || !server_ans) return 1;

    size_t payload_size = sizeof(server_ans_t) - sizeof(long);

    if (msgsnd(self->msqid, server_ans, payload_size, 0) < 0) {
        perror("msgrcv");
        return 1;
    }

    return 0;
}

int register_client(sys_v_queue_t *sys_v_queue, ch_arr_t *ch_arr){
    server_cmd_t server_cmd;
    server_ans_t server_ans = {0};

    int is_new = get_cmd(sys_v_queue, &server_cmd);
    if (is_new) return is_new;

    server_ans.is_success = 1;
    server_ans.mtype      = server_cmd.pid + 1;

    ch_t * ch = connect_channel(server_cmd.tx_path, server_cmd.rx_path);
    if (!ch) {
        server_ans.is_success = 0;
        send_ans(sys_v_queue, &server_ans);
        return -1;
    }
    ch->pid = server_cmd.pid;

    if (ch_arr->ops->add_ch(ch_arr, ch)){
        server_ans.is_success = 0;
        send_ans(sys_v_queue, &server_ans);
        return -1;
    }

    send_ans(sys_v_queue, &server_ans);
    return 0;
}

sys_v_queue_t *create_sys_v_queue(){
    sys_v_queue_t* sys_v_queue = malloc(sizeof(sys_v_queue_t));
    
    if (!sys_v_queue){
        perror("Memory error");
        return NULL;    
    }

    key_t key    = ftok("/", 'M');
    int   msgflg = IPC_CREAT | 0666;

    if ((sys_v_queue->msqid = msgget(key, msgflg)) < 0) {
        perror("msgget");
        free(sys_v_queue);
        return NULL;
    }

    sys_v_queue->sys_v_queue_ops = default_sys_v_queue_ops;
    return sys_v_queue;
}

void destroy_sys_v_queue(sys_v_queue_t* sys_v_queue){
    msgctl(sys_v_queue->msqid, IPC_RMID, NULL);
    free(sys_v_queue);
}
