#include "sys_v_queue.h"
#include <sys/msg.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

int send_file(sys_v_queue_t* self, int ans_fd, int is_last_msg){
    if (!self || ans_fd < 0){
        fprintf(stderr, "nullptr\n");
        return 1;
    }

    daemon_ans_t *daemon_ans = calloc(1, sizeof(daemon_ans_t));
    if (!daemon_ans) {
        fprintf(stderr, "mem_error\n");
        return 1;
    }

    daemon_ans->mtype = daemon_ANS;
    size_t payload_size  = sizeof(daemon_ans_t) - sizeof(long);

    int is_last;
    do {
        ssize_t msg_size = read(ans_fd, daemon_ans->msg, MAX_MSG_SIZE - 1);
        if (msg_size < 0) {
            free(daemon_ans);
            fprintf(stderr, "read error\n");
            return 1;
        }

        daemon_ans->msg[msg_size] = '\0';

        is_last = !msg_size;
        daemon_ans->is_last = is_last && is_last_msg;
        if (msgsnd(self->msqid, daemon_ans, payload_size, 0)  < 0){
            free(daemon_ans);
            fprintf(stderr, "msgsend error\n");
            return 1;
        }

    } while (!is_last);

    free(daemon_ans);
    return 0;
}

int send_text(sys_v_queue_t* self, const char *text, int is_last_msg){
    if (!self || !text){
        fprintf(stderr, "nullptr\n");
        return 1;
    }

    daemon_ans_t *daemon_ans = calloc(1, sizeof(daemon_ans_t));
    if (!daemon_ans) {
        fprintf(stderr, "mem_error");
        return 1;
    }
    size_t payload_size  = sizeof(daemon_ans_t) - sizeof(long);

    daemon_ans->mtype   = daemon_ANS;
    daemon_ans->is_last = is_last_msg;
    strncpy(daemon_ans->msg, text, MAX_MSG_SIZE - 1);
    daemon_ans->msg[MAX_MSG_SIZE - 1] = '\0';

    if (msgsnd(self->msqid, daemon_ans, payload_size, 0) < 0){
        fprintf(stderr, "msgsend error\n");
        free(daemon_ans);
        return 1;
    }

    free(daemon_ans);
    return 0;
}

/*
-1 = error
 0 = no command
 1 = normal
*/
int get_command(sys_v_queue_t* self, command_t *command){
    if (!self || !command){
        fprintf(stderr, "nullptr error\n");
        return -1;
    }

    size_t payload_size = sizeof(command_t) - sizeof(long);

    ssize_t res = msgrcv(self->msqid, command, payload_size, -CMD_HIST, IPC_NOWAIT);

    if (res < 0) {
        if (errno == ENOMSG) return 0;
        fprintf(stderr, "msgrcv");
        return -1;
    }

    return 1;
}

sys_v_queue_t *create_sys_v_queue(){
    sys_v_queue_t* sys_v_queue = calloc(1, sizeof(sys_v_queue_t));
    
    if (!sys_v_queue){
        perror("Memory error");
        return NULL;    
    }

    key_t key = ftok("/", 'M');
    int   msgflg = IPC_CREAT | 0666;
    if ((sys_v_queue->msqid = msgget(key, msgflg )) < 0) {
        perror("msgget");
        return NULL;
    }

    sys_v_queue->sys_v_queue_ops = default_sys_v_queue_ops;
    return sys_v_queue;
}

void destroy_sys_v_queue(sys_v_queue_t* sys_v_queue){
    if (!sys_v_queue) return;
    msgctl(sys_v_queue->msqid, IPC_RMID, NULL);
    free(sys_v_queue);
}