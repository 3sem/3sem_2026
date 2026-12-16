#ifndef CH_ARR_H_
#define CH_ARR_H_

#include "FIFO.h"
#include <sys/select.h>

typedef struct {
    int     max_read_fd;
    fd_set  readfds;
    fd_set  masterfd;

    struct timeval time_wait;
} fd_set_t;

typedef struct ch_arr_struct ch_arr_t;

typedef struct{
    int (*add_ch)(ch_arr_t *self, ch_t *);
} ch_arr_ops_t;

struct ch_arr_struct{
    ch_t  **arr;
    size_t  size;
    size_t  capacity;

    fd_set_t fd_set;

    const ch_arr_ops_t *ops;
};

int add_ch(ch_arr_t *ch_arr, ch_t *ch);

static const ch_arr_ops_t default_ch_arr_ops = {
    .add_ch = add_ch,
};

void      destroy_ch_arr(ch_arr_t *ch_arr);
ch_arr_t *create_ch_arr();

#endif