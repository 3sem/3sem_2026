#include "ch_arr.h"

#include <stdlib.h>

#define START_CH_ARR_CAPACITY 64

ch_arr_t *create_ch_arr(){
    ch_arr_t *ch_arr = calloc(1, sizeof(ch_arr_t));
    if (!ch_arr) return NULL;
    
    ch_arr->capacity = START_CH_ARR_CAPACITY;
    ch_arr->size     = 0;
    ch_arr->arr      = calloc(ch_arr->capacity, sizeof(ch_t *));
    if (!ch_arr->arr){
        free(ch_arr);
        return NULL;
    }

    FD_ZERO(&ch_arr->fd_set.masterfd);
    FD_SET (0, &ch_arr->fd_set.masterfd);
    ch_arr->fd_set.max_read_fd = 0;

    ch_arr->ops = &default_ch_arr_ops;

    return ch_arr;
}

int add_ch(ch_arr_t *ch_arr, ch_t *ch){
    ch_arr->arr[ch_arr->size] = ch;
    ch_arr->size++;

    if (ch_arr->size == ch_arr->capacity){
        int new_capacity = ch_arr->capacity * 2;

        ch_t **new_arr = realloc(ch_arr->arr, new_capacity);
        if (!new_arr) return 1;

        ch_arr->capacity = new_capacity;
        ch_arr->arr = new_arr;
    }

    if (ch->rx_ch > ch_arr->fd_set.max_read_fd){
        ch_arr->fd_set.max_read_fd = ch->rx_ch;
    }

    FD_SET(ch->rx_ch, &ch_arr->fd_set.masterfd);

    return 0;
}

void destroy_ch_arr(ch_arr_t *ch_arr){
    if (!ch_arr) return;

    for (int ch_i = 0; ch_i < ch_arr->capacity; ch_i++){
        disconnect_channel(ch_arr->arr[ch_i]);
    }

    free(ch_arr->arr);
    free(ch_arr);
}