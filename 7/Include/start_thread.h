#ifndef START_THREAD_H_
#define START_THREAD_H_

#include "FIFO.h"

typedef struct {
    ch_t *ch;
    char source[256];
} thread_arg_t;

void start_send_thread(ch_t *ch, const char *filename);

#endif