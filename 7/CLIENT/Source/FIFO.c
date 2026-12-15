#ifdef FIFO

#include "FIFO.h"

#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

#define MAX_PATH_SIZE 1024

void send_ser_cmd(ch_t *ch, const char *msg){
    write(ch->tx_ch, msg, strlen(msg));
}

void get_ser_ans(ch_t *ch, buffer_t *buffer, const char *dest){
    off_t bytes_read = -1;

    if (read(ch->rx_ch, &bytes_read, sizeof(bytes_read)) != sizeof(bytes_read)) {
        fprintf(stderr, "get server ans error\n");
        return;
    }

    if (bytes_read < 0) {
        fprintf(stderr, "no such file\n");
        return;
    }

    int output_fd = open(dest, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (output_fd == -1) {
        fprintf(stderr, "create file error");
        return;
    }

    while (bytes_read > 0) {
        buffer->actions->write_in_buffer(buffer, ch->rx_ch);
        if (buffer->size <= 0) {
            fprintf(stderr, "read error");
            break;
        }

        buffer->actions->read_from_buffer(buffer, output_fd);
        bytes_read -= buffer->size;
    }

    fprintf(stderr, "file has been received\n");

    close(output_fd);
}

ch_t *create_channel (const char *path){
    if (!path){
        perror("fifo path error");
        return NULL;  
    }

    ch_t* ch = malloc(sizeof(ch_t));
    if (!ch){
        perror("Memory error");
        return NULL;    
    }

    ch->tx_path = malloc(MAX_PATH_SIZE);
    ch->rx_path = malloc(MAX_PATH_SIZE);

    sprintf(ch->rx_path, "%s1", path);
    sprintf(ch->tx_path, "%s2", path);

    if (mkfifo(ch->tx_path, 0666) == -1) {
        perror("mkfifo error");
        return NULL;
    }

    if (mkfifo(ch->rx_path, 0666) == -1) {
        perror("mkfifo error");
        unlink(ch->tx_path);
        return NULL;
    }

    ch->ops   = &default_channel_ops;

    ch->ops->open_read_ch (ch);
    ch->ops->open_write_ch(ch);

    return ch;
}

void destroy_channel(ch_t *ch){
    if (!ch) return;

    if (ch->rx_ch != -1) close(ch->rx_ch);
    if (ch->tx_ch != -1) close(ch->tx_ch);

    if (ch->rx_path)     {unlink(ch->rx_path); free(ch->rx_path);}
    if (ch->tx_path)     {unlink(ch->tx_path); free(ch->tx_path);}

    free(ch);
}

void open_read_ch(ch_t *ch){
    ch->rx_ch = open(ch->rx_path, O_RDWR);
}

void close_read_ch(ch_t *ch){
    close(ch->rx_ch);
}

void open_write_ch(ch_t *ch){
    ch->tx_ch = open(ch->tx_path, O_RDWR | O_NONBLOCK);
}

void close_write_ch(ch_t *ch){
    close(ch->tx_ch);
}

#endif