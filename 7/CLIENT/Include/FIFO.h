#ifndef FIFO_H_
#define FIFO_H_

#include "buffer.h"

typedef struct Channel ch_t;

typedef struct {
    void (*open_read_ch  ) (ch_t *ch);
    void (*open_write_ch ) (ch_t *ch);
    void (*close_read_ch ) (ch_t *ch);
    void (*close_write_ch) (ch_t *ch);

} ChannelOps;

struct Channel {
    int   rx_ch;
    int   tx_ch;

    char *rx_path;
    char *tx_path;

    const ChannelOps *ops;
};

void open_read_ch  (ch_t *ch);
void open_write_ch (ch_t *ch);
void close_read_ch (ch_t *ch);
void close_write_ch(ch_t *ch);


static const ChannelOps default_channel_ops = {
    .open_read_ch   = open_read_ch  ,
    .open_write_ch  = open_write_ch ,
    .close_read_ch  = close_read_ch ,
    .close_write_ch = close_write_ch,
};

ch_t *create_channel (const char *path);
void  destroy_channel(ch_t *ch);

void get_ser_ans (ch_t *ch, buffer_t *buffer, const char *dest);
void send_ser_cmd(ch_t *ch, const char *msg);
#endif