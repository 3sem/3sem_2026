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

    int is_closed;

    pid_t pid;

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

ch_t *connect_channel (const char *tx_path, const char *rx_path);
void disconnect_channel(ch_t *ch);

void send_ser_ans(ch_t *ch, buffer_t *buffer, const char *source);

#endif