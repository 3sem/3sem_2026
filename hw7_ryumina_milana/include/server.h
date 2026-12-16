#ifndef SERVER_H
#define SERVER_H

#include "common.h"
#include "thread_pool.h"

typedef struct {
    //Файловый дескриптор» (fd). Это обычное целое число (int), номерок в гардеробе.
    //открытые файловые дескрипторы его труб
    int     tx_fd;
    int     rx_fd;
    int     is_active; /*Чтобы сервер понимал, какие ячейки массива сейчас заняты живыми клиентами, 
    а какие свободны, в каждой ячейке есть флажок is_active:
    0 — место свободно. Когда клиент отключается (DISCONNECT), сервер очищает его ячейку и снова ставит is_active = 0*/
    int     active_tasks;      // Сколько потоков сейчас шлют файлы этому клиенту
    int     disconnect_pending;// Флаг, что клиент попросил отключиться «клиент уже ушёл, надо закрыть слот, как только последний поток дошлёт ему файл»
    pthread_mutex_t rx_mutex; //личный замок клиента, чтобы два потока не перемешали байты двух разных файлов, если клиент заказал два файла подряд.

} ClientInfo; //карточка одного подключённого клиента в массиве clients[64]

typedef struct {
    int     client_idx;
    char    filename[MAX_FILENAME_LEN];
} FileTask; //аргумент, который передаётся в пул потоков

extern ClientInfo clients[]; //сам массив карточек
extern ThreadPool *global_pool;

void close_client_connection(int idx);
void send_file_to_client(void *arg);
void process_client_command(int idx, const char *command);
int register_new_client(const char *tx_path, const char *rx_path);
void process_registration_commands(int server_fifo_fd, fd_set *master_fds, int *max_fd);

#endif // SERVER_H
