#include "server.h"

int main(void) {
    //Игнорирует сигнал SIGPIPE 
    //чтобы сервер не упал, если клиент внезапно закроется во время отправки ему файла.
    signal(SIGPIPE, SIG_IGN);


    //Создаёт tmp/server через mkfifo и открывает его с O_RDWR
    mkdir("tmp", 0755);
    if (mkfifo(SERVER_FIFO_PATH, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo server");
        return 1;
    }
    int server_fifo_fd = open(SERVER_FIFO_PATH, O_RDWR);
    if (server_fifo_fd == -1) {
        perror("open server fifo");
        return 1;
    }

    //Создаёт и инициализирует пул из 8 потоков
    global_pool = thread_pool_create(MAX_THREADS);
    if (!global_pool) return 1;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].tx_fd = -1;
        clients[i].rx_fd = -1;
    }

    /*Заводит набор дескрипторов master_fds и кладёт туда server_fifo_fd
    Это главный список» всех каналов, за которыми сервер следит прямо сейчас. Без него на каждом круге цикла while (1) 
    пришлось бы заново собирать этот список с нуля, обходя весь массив клие
    read_fds — копия пульта, которую мы отдаём функции select*/
    fd_set master_fds, read_fds;
    FD_ZERO(&master_fds); //выключить все 1024 лампочки на главном пульте (очистить перед стартом).
    FD_SET(server_fifo_fd, &master_fds); //и кладёт туда server_fifo_fd. Вообще set - включить одну конкретную лампочку с номером 
    /* FD_CLR(fd, &set)	Clear (очистить)	Выключает лампочку с номером fd
       FD_ISSET(server_fifo_fd, &read_fds) — посмотреть на пульт read_fds и спросить: 
    "лампочка server_fifo_fd сейчас горит?" да/нет*/

    int max_fd = server_fifo_fd; //самый большой номер активной трубы среди всех наших труб (8 шт)

    printf("Server ready. Waiting...\n");

    while (1) { 
        //Копирует master_fds в read_fds (потому что select портит переданный ему набор, 
        //оставляя там только сработавшие дескрипторы)
        read_fds = master_fds;
        int ready = select(max_fd + 1, &read_fds, NULL, NULL, NULL); /*Усыпи мою программу. 
        Разбуди только тогда, когда в какую-нибудь из труб с горящими
        lампочками придут данные на чтение» (остальные три NULL означают: «на запись и ошибки не смотрим, ждём бесконечно без таймера»).
        Когда данные приходят, select тушит все лампочки на read_fds, кроме тех, куда реально пришли письма, и возвращает в переменную ready число
        горящих лампочек (например, 1).

        man:
        .   Вообще int select(int nfds, fd_set *readfds, fd_set *writefds,
           fd_set *exceptfds, struct timeval *timeout);
            • nfds — максимальный номер дескриптора из всех наборов плюс 1 
            (ядро проверяет номера от 0 до nfds - 1), сколько первых лампочек проверять
            • readfds — набор дескрипторов, где ждёшь готовности к чтению (включая EOF и
            входящие подключения на слушающем сокете).
            • writefds — набор дескрипторов, готовых к записи без блокировки.
            • exceptfds — набор для особых/исключительных состояний
            NULL — ждать бесконечно, нули — неблокирующая проверка 
    */
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        if (FD_ISSET(server_fifo_fd, &read_fds)) {//осталась ли гореть лампочка приёмной трубы server_fifo_fd? Если да — значит, кто-то новый бросил туда заявку REGISTER, и мы идём его регистрировать.
           process_registration_commands(server_fifo_fd, &master_fds, &max_fd);//регистрирует новых клиентов.
           if (--ready == 0) continue;
        }

        /*	Проходит по активным клиентам: если сработал чей-то tx_fd, читает команды, 
        режет по \n и передаёт в process_client_command. Если клиент отключился — 
        убирает его tx_fd из master_fds через FD_CLR.*/
        for (int i = 0; i < MAX_CLIENTS && ready > 0; i++) {
            if (clients[i].is_active && FD_ISSET(clients[i].tx_fd, &read_fds)) { //
                ready--;
                int fd = clients[i].tx_fd;
                char buffer[1024];
                ssize_t n = read(fd, buffer, sizeof(buffer) - 1); //читает команды. буфер все новое ест
                if (n > 0) {
                    buffer[n] = '\0';
                    char *saveptr;
                    
                    /*
                    strtok_r(buffer, "\n", &saveptr)	
                    Делает то же самое, что strtok, но позицию разреза сохраняет в
                    нашу личную переменную saveptr.	Буква _r означает reentrant (потокобезопасная). 
                    Можно безопасно резать разные строки одновременно, ничего не перетирая.
                    */
                    char *line = strtok_r(buffer, "\n", &saveptr);
                    while (line != NULL) {
                        process_client_command(i, line);
                        line = strtok_r(NULL, "\n", &saveptr);
                    }
                    // Если клиент отключился, удаляем его из select
                    if (!clients[i].is_active || clients[i].disconnect_pending) {
                        FD_CLR(fd, &master_fds);
                    }
                }
            }
        }
    }

    thread_pool_destroy(global_pool);
    close(server_fifo_fd);
    unlink(SERVER_FIFO_PATH);
    return 0;
}
