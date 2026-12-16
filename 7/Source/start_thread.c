#include "start_thread.h"

#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static void *worker_func(void *raw_arg) {
    thread_arg_t *arg = (thread_arg_t *)raw_arg;
    fprintf(stderr, "<%s>\n", arg->source);

    buffer_t * buffer;
    if (!(buffer = create_buffer())){
        fprintf(stderr, "create buffer error\n");
        free(arg);
        return NULL;
    }
    
    send_ser_ans(arg->ch, buffer, arg->source);
    destroy_buffer(buffer);

    free(arg);
    return NULL;
}

void start_send_thread(ch_arr_t *ch_arr, size_t *ch_i, const char *cl_command){
    char cmd[1024]; 
    char filename[1024];
    ch_t *ch = ch_arr->arr[*ch_i];

    sscanf(cl_command, "%s%*[' ']%[^\n]", cmd, filename);
    
    if (!strcmp(cmd, "GET")){
        thread_arg_t *arg = malloc(sizeof(thread_arg_t));
        if (!arg) return;

        arg->ch = ch;
        strncpy(arg->source, filename, sizeof(arg->source) - 1);
        arg->source[sizeof(arg->source) - 1] = '\0';

        pthread_t pthread;
        if (pthread_create(&pthread, NULL, worker_func, arg) == 0) {
            pthread_detach(pthread);
        } 
        else {
            perror("pthread_create");
            free(arg);
        }
    }
    else if (!strcmp(cmd, "EXIT")){
        FD_CLR(ch->rx_ch, &ch_arr->fd_set.masterfd);
        disconnect_channel(ch);
        ch_arr->arr[*ch_i] = ch_arr->arr[ch_arr->size - 1];
        ch_arr->size--;
        (*ch_i)--;
        fprintf(stderr, "CLIENT DESTROYED\n\tleft: %zu\n", ch_arr->size);
    }
    else fprintf(stderr, "No such command\n");
}