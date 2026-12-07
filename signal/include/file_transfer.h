#ifndef FILE_TRANSFER_H
#define FILE_TRANSFER_H

#include <sys/types.h>

int send_file(pid_t receiver_pid, const char *input_path);
int receive_file(const char *output_path);

#endif
