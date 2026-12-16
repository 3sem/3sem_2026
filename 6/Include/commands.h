#ifndef COMMANDS_H_
#define COMMANDS_H_

#include "sys_v_queue.h"
#include "monitor.h"

#define SEND_MSG(MSG, is_last) \
    {if  (sys_v_queue) {sys_v_queue->sys_v_queue_ops.send_text(sys_v_queue, MSG, is_last);} \
    else {printf("%s", MSG);}}

#define SEND_FILE(FD, is_last) \
    {if  (sys_v_queue) {sys_v_queue->sys_v_queue_ops.send_file(sys_v_queue, FD, is_last);} \
    else {print_fd(FD);}}

void print_fd(int fd);
int complite_command(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);

#endif