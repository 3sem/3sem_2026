#include "FIFO.h"

#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

void send_ser_ans(ch_t *ch, buffer_t *buffer, const char *source){
    off_t file_size = -1;

    int input_fd = open(source, O_RDONLY);
    if (input_fd == -1) {
        perror("file open error");
        write(ch->tx_ch, &file_size, sizeof(file_size));
        return;
    }

    struct stat st;
    file_size = (fstat(input_fd, &st) == -1) ? -1 : st.st_size;
    if (write(ch->tx_ch, &file_size, sizeof(file_size)) != sizeof(file_size)) {
        fprintf(stderr, "send error\n");
        close(input_fd);
        return;
    }

    while ((buffer->actions->write_in_buffer(buffer, input_fd)) > 0){
        buffer->actions->read_from_buffer(buffer, ch->tx_ch);
    }

    fprintf(stderr, "file was sended!\n");
    close(input_fd);
}

ch_t *connect_channel (const char *tx_path, const char *rx_path){
    if (!tx_path || !rx_path){
        perror("fifo path error");
        return NULL;
    }   

    ch_t* ch = malloc(sizeof(ch_t));
    
    if (!ch){
        perror("Memory error");
        return NULL;    
    }

    ch->tx_path = strdup(tx_path);
    if (!ch->tx_path) {
        perror("strdup error");
        free(ch);
        return 0;
    }

    ch->rx_path = strdup(rx_path);
    if (!ch->rx_path) {
        perror("strdup error");

        free(ch->tx_path);
        free(ch);
        
        return 0;
    }

    ch->is_closed = 0;

    ch->ops   = &default_channel_ops;
    
    ch->ops->open_write_ch(ch);
    ch->ops->open_read_ch (ch);
    
    return ch;
}

void disconnect_channel(ch_t *ch){
    if (!ch) return;

    if (ch->rx_ch != -1) close(ch->rx_ch);
    if (ch->tx_ch != -1) close(ch->tx_ch);

    if (ch->rx_path)     free(ch->rx_path);
    if (ch->tx_path)     free(ch->tx_path);

    free(ch);
}

void open_read_ch(ch_t *ch){
    ch->rx_ch = open(ch->rx_path, O_RDWR | O_NONBLOCK);
}

void close_read_ch(ch_t *ch){
    if (ch > 0) close(ch->rx_ch);
}

void open_write_ch(ch_t *ch){
    ch->tx_ch = open(ch->tx_path, O_RDWR | O_NONBLOCK);
}

void close_write_ch(ch_t *ch){
    if (ch > 0) close(ch->tx_ch);
}