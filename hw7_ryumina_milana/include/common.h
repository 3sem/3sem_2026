#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/select.h>
#include <pthread.h>
#include <errno.h>
#include <signal.h>

#define SERVER_FIFO_PATH "tmp/server" //файл-общ труба для регистрации
#define CLIENT_PREFIX    "tmp/client_" //файл для канала криента с _ тк много и номера даем, чтобы нет гонок
#define MAX_FILENAME_LEN 256
#define BUFFER_SIZE      4096 //порции для отправки файла по трубе
#define MAX_CLIENTS      64

//выбранные нами команды для протокола нашего
#define CMD_REGISTER  "REGISTER" 
#define CMD_GET       "GET"
#define CMD_DISCONNECT "DISCONNECT"
#define RESP_ACK      "ACK"

#endif // COMMON_H