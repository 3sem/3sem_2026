#include "FIFO.h"
#include "sys_v_queue.h"
#include "start_thread.h"
#include "signals.h"

#include <fcntl.h>
#include <string.h>
#include <sys/select.h>
#include <sys/signalfd.h>
#include <pthread.h>
#include <stdlib.h>

#define MAX_COMMAND_SIZE 1024
#define BUF_SIZE         256

static void destroy_server(ch_arr_t *ch_arr, sys_v_queue_t *sys_v_queue, int signal_fd);


int main (int argc, const char **argv) {
    ch_arr_t      *ch_arr;
    sys_v_queue_t *sys_v_queue;

    int signal_fd;
    struct signalfd_siginfo info;

    char cmd[BUF_SIZE];

    fprintf(stderr, "creat ch arr...\n");
    if (!(ch_arr = create_ch_arr())) return 1;
    fprintf(stderr, "ch arr was created!\n");

    fprintf(stderr, "create sys_v_queue...\n");
    if (!(sys_v_queue = create_sys_v_queue())) return 1;
    fprintf(stderr, "sys v queue was created!\n");

    fprintf(stderr, "stop signals...\n");
    if ((signal_fd = initialize_signals()) == -1) return 1;
    fprintf(stderr, "signals was stopped!\n");

    while (1){      
        if (register_client(sys_v_queue, ch_arr) == 0){
            fprintf(stderr, "NEW CLIENT\n");
        }

        if (read(signal_fd, &info, sizeof(info)) == sizeof(info)) {
            if (info.ssi_signo == SIGTERM || info.ssi_signo == SIGINT) {
                destroy_server(ch_arr, sys_v_queue, signal_fd);
            }
        }

        ch_arr->fd_set.readfds = ch_arr->fd_set.masterfd;
        ch_arr->fd_set.time_wait.tv_sec  = 1;
        ch_arr->fd_set.time_wait.tv_usec = 0;
    
        int ret = select(ch_arr->fd_set.max_read_fd + 1, &ch_arr->fd_set.readfds, NULL, NULL, &ch_arr->fd_set.time_wait);
        if (ret == -1){
            fprintf(stderr, "select error\n");
            break;
        }
        if (ret == 0) continue;

        if (FD_ISSET(0, &ch_arr->fd_set.readfds)) {
            ssize_t n = read(0, cmd, BUF_SIZE - 1);

            if (n > 0 && !strncmp(cmd, "exit", sizeof("exit") - 1)) break;
        }

        for (size_t ch_i = 0; ch_i < ch_arr->size; ch_i++){
            if (FD_ISSET(ch_arr->arr[ch_i]->rx_ch, &ch_arr->fd_set.readfds)){
                ssize_t n = read(ch_arr->arr[ch_i]->rx_ch, cmd, BUF_SIZE);
                if (n > 0){
                    cmd[n] = '\0';
                    start_send_thread(ch_arr, &ch_i, cmd);
                }
            }
        }
    }

    destroy_server(ch_arr, sys_v_queue, signal_fd);

    return 0;
}

static void destroy_server(ch_arr_t *ch_arr, sys_v_queue_t *sys_v_queue, int signal_fd){
    destroy_ch_arr(ch_arr);
    destroy_sys_v_queue(sys_v_queue);
    shutdown_signals(signal_fd);
    fprintf(stderr, "SERVER was destroyed\n");

    exit(0);
}