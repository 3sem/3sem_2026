#ifndef START_THREAD_H_
#define START_THREAD_H_

#include "FIFO.h"
#include "ch_arr.h"

typedef struct {
    ch_t     *ch;
    char      source[256];
} thread_arg_t;

void start_send_thread(ch_arr_t *ch, size_t *ch_i, const char *cl_command);

#endif //sigpipe защита