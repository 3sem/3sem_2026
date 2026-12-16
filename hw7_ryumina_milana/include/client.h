#ifndef CLIENT_H
#define CLIENT_H

#include "common.h"

typedef struct {
    int     pid;
    int     tx_fd; //дескриптор трубы, КУДА клиент пишет 
    int     rx_fd; //(дескриптор) трубы, ОТКУДА клиент читает ответы и файлы
    char    tx_fifo[256]; //Путь к трубе tx на диске: "tmp/client_23855/tx"
    char    rx_fifo[256]; //Путь к трубе rx на диске: "tmp/client_23855/rx"
} Client; //анкета клиента

int register_client (Client *client);
int send_get_command(Client *client, const char *filename); //попросить конкретный файл
int receive_file    (Client *client, const char *orig_filename); //принять этот файл и сохранить на диск

#endif // CLIENT_H
