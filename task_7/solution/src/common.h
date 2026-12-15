#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>

/* Общеизвестный FIFO сервера: сюда клиенты пишут REGISTER <tx> <rx> */
#define REGISTER_FIFO "/tmp/fsrv_register"

#define MAX_CLIENTS 64
#define MAX_LINE 512
#define CHUNK (64 * 1024)

/*
 * Протокол (всё текстом, строки заканчиваются '\n'):
 *   клиент -> сервер (общий FIFO): REGISTER <tx_fifo> <rx_fifo>
 *   сервер -> клиент (rx):         ACK | ERR <причина>
 *   клиент -> сервер (tx):         GET <имя> | QUIT
 *   сервер -> клиент (rx):         OK <размер>\n<байты файла> | ERR <причина>
 */

/* Файлы, которые раздаёт сервер; список известен обеим сторонам заранее. */
static const char *const FILE_LIST[] = { "small.txt", "medium.bin", "big.bin" };
#define FILE_COUNT (sizeof(FILE_LIST) / sizeof(FILE_LIST[0]))

#endif
