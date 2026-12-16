#include "client.h"

/*rgc — количество слов, переданных при запуске программы, а argv — массив этих слов.
В argv[0] имя запускаемой программы ("./client"), 
а в argv[1], argv[2] и далее — имена файлов, чтобы скачать*/
int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <file1> [file2] ...\n", argv[0]);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN); //при обрыве связи клиент не умрёт

    Client client = {0}; //создаёт анкету клиента 
    client.pid = getpid(); // узнаёт у операционной системы уникальный номер текущего процесса =Ю неск клиентов одновременно, у каждого будут свои личные трубы 
    char dir_path[240];

    /*склеивает текстовые пути из константы CLIENT_PREFIX ("tmp/client_") и номера процесса
    • dir_path становится "tmp/client_26429"
    • client.tx_fifo становится "tmp/client_26429/tx"
    • client.rx_fifo становится "tmp/client_26429/rx"*/
    snprintf(dir_path, sizeof(dir_path), "%s%d", CLIENT_PREFIX, client.pid);
    snprintf(client.tx_fifo, sizeof(client.tx_fifo), "%s/tx", dir_path);
    snprintf(client.rx_fifo, sizeof(client.rx_fifo), "%s/rx", dir_path);

    if (register_client(&client) != 0) { //(регистрация) на сервере
    /*Вызывает функцию из client.c, которая создаёт на диске папку и две трубы, 
    стучится в tmp/server и ждёт от сервера подтверждения "ACK"*/
        fprintf(stderr, "Registration failed\n");
        return 1;
    }

    //Цикл скачивания всех заказанных файлов
    //по очереди берёт каждый файл, который ты указала в командной строке (argv[1], argv[2]...).
    for (int i = 1; i < argc; i++) {
        if (send_get_command(&client, argv[i]) == 0) { //отправляет серверу текстовую команду "GET <имя_файла>\n" (send_get_command),
            receive_file(&client, argv[i]);
        }
    }

    // Уведомляем сервер об отключении, чтобы сервер понял, 
    //что клиент уходит, и освободил его ячейку в массиве clients для будущих клиентов.
    write(client.tx_fd, CMD_DISCONNECT "\n", strlen(CMD_DISCONNECT) + 1);

    //акрывает у себя оба файловых дескриптора
    close(client.tx_fd);
    close(client.rx_fd);
    
    //удаляет с диска файлы виртуальных труб tx и rx.
    unlink(client.tx_fifo);
    unlink(client.rx_fifo);

    //удаляет пустую папку tmp/client_26429.
    rmdir(dir_path);
    return 0;
}
