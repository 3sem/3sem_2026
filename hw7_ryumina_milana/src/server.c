#include "server.h"

ClientInfo clients[MAX_CLIENTS] = {0};
ThreadPool *global_pool = NULL; //иниц пула потоков, созданного в ашнике

int find_free_client_slot(void) { //• ищет в массиве clients первую ячейку, где is_active == 0
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].is_active) return i;
    }
    return -1;
}

// Вызывать только под блокировкой или когда active_tasks == 0
void cleanup_client_slot(int idx) {
    if (clients[idx].tx_fd != -1) close(clients[idx].tx_fd);
    if (clients[idx].rx_fd != -1) close(clients[idx].rx_fd);
    pthread_mutex_destroy(&clients[idx].rx_mutex);
    memset(&clients[idx], 0, sizeof(ClientInfo));
    clients[idx].tx_fd = -1;
    clients[idx].rx_fd = -1;
}

//безопасно закрывает клиента
void close_client_connection(int idx) {
    if (idx < 0 || idx >= MAX_CLIENTS || !clients[idx].is_active) return;

    pthread_mutex_lock(&clients[idx].rx_mutex);
    if (clients[idx].active_tasks > 0) {
        // Поток ещё шлёт файл — отложим закрытие? ставим флаг disconnect_pending = 1
        clients[idx].disconnect_pending = 1; //спец флаг
        pthread_mutex_unlock(&clients[idx].rx_mutex);
        return;
    }
    pthread_mutex_unlock(&clients[idx].rx_mutex);
    cleanup_client_slot(idx); //закрывает дескрипторы, уничтожает мьютекс, обнуляет структуру
}


void send_file_to_client(void *arg) {
    FileTask *task = (FileTask *)arg;
    if (!task) return;

    int idx = task->client_idx;
    ClientInfo *cl = &clients[idx];

    //Открывает файл на диске через fopen(..., "rb"). Если файла 
    //нет — file_size остаётся -1. Если есть — узнаёт его размер через 
    //fseek + ftell
    FILE *file = fopen(task->filename, "rb");
    int64_t file_size = -1;

    if (file) {
        fseek(file, 0, SEEK_END);
        file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
    }

    pthread_mutex_lock(&cl->rx_mutex);//Блокирует личный мьютекс клиента 
    int send_ok = 0; //флаг того, прошёл ли ответ клиенту без сбоев (1 — всё дошло целиком, 0 — связь или чтение оборвались
    if (write(cl->rx_fd, &file_size, sizeof(file_size)) == sizeof(file_size) && file) {
        if (!file) {
            send_ok = 1; // Штатно сообщили клиенту, что файла нет (-1)
        }
        else {
            char buffer[BUFFER_SIZE];
            size_t total_sent = 0;
            while (total_sent < (size_t)file_size) { //пока все не прочитали - читаем и считаем кол-во прочитанных
                size_t bytes_read = fread(buffer, 1, sizeof(buffer), file);
                if (bytes_read == 0) break;
                if (write(cl->rx_fd, buffer, bytes_read) != (ssize_t)bytes_read) break;
                total_sent += bytes_read;
            }
            send_ok = (total_sent == (size_t)file_size); //если смогли все из файла отправить, то успех, иначе 0
        }
    }
    if (file) fclose(file);


    cl->active_tasks--; //опа минус задача
     if (!send_ok) { //то если неуспех случился
        // Поток данных нарушен — помечаем клиента на отключение, чтобы не рассинхронизировать протокол
        cl->disconnect_pending = 1;
    }
    int should_cleanup = (cl->active_tasks == 0 && cl->disconnect_pending); // Если задач больше нет (0) и висел флаг disconnect_pending — подчищает слот клиента.
    pthread_mutex_unlock(&cl->rx_mutex);

    if (should_cleanup) {
        cleanup_client_slot(idx);
    }
    free(task); //освобождает free(task).
}


//разбирает команду клиента из его tx_fd(клиент серверу)
void process_client_command(int idx, const char *command) {
    if (idx < 0 || idx >= MAX_CLIENTS || !clients[idx].is_active) return; //проверка валидности индекса работкика-потока

    if (strncmp(command, CMD_DISCONNECT, strlen(CMD_DISCONNECT)) == 0) {
        close_client_connection(idx);
        return;
    }

    if (strncmp(command, CMD_GET, strlen(CMD_GET)) == 0) { //Если это GET <filename> 
        char filename[MAX_FILENAME_LEN];
        if (sscanf(command + strlen(CMD_GET), "%255s", filename) != 1) return;

        FileTask *task = malloc(sizeof(FileTask)); //создаёт в куче (malloc) структуру FileTask
        if (!task) return;

        task->client_idx = idx; // по структуре из ашника это то с кем дейтвие делать
        snprintf(task->filename, sizeof(task->filename), "%s", filename); //прописываем имя файла для отправки туда

        pthread_mutex_lock(&clients[idx].rx_mutex);
        clients[idx].active_tasks++; //увеличивает счётчик active_tasks(сколько в него пишут) клиента 
        pthread_mutex_unlock(&clients[idx].rx_mutex);

        thread_pool_add(global_pool, send_file_to_client, task);//отдаёт задачу в пул 
    }
}


//рега нового
int register_new_client(const char *tx_path, const char *rx_path) {
    int idx = find_free_client_slot(); //Находит свободный слот
    if (idx == -1) return -1;

    //Открывает обе трубы клиента с флагом O_RDWR
    int tx_fd = open(tx_path, O_RDWR);
    if (tx_fd == -1) return -1;

    int rx_fd = open(rx_path, O_RDWR);
    if (rx_fd == -1) {
        close(tx_fd);
        return -1;
    }

    //Заполняет карточку clients[idx], инициализирует его личный rx_mutex
    clients[idx].tx_fd = tx_fd;
    clients[idx].rx_fd = rx_fd;
    clients[idx].is_active = 1;
    clients[idx].active_tasks = 0;
    clients[idx].disconnect_pending = 0;
    pthread_mutex_init(&clients[idx].rx_mutex, NULL);

    // По условию ACK отправляем в RX-канал(приём клиентом от сервера) клиента
    if (write(rx_fd, RESP_ACK, strlen(RESP_ACK)) < 0) {
        perror("write ACK");  //если анлак
        cleanup_client_slot(idx);
        return -1;
    }

    return idx;
}


//парсинг файла и вызов созд новых клиентов
void process_registration_commands(int server_fifo_fd, fd_set *master_fds, int *max_fd) {
    char buffer[1024];
    ssize_t n = read(server_fifo_fd, buffer, sizeof(buffer) - 1);
    if (n <= 0) return;
    buffer[n] = '\0';

    /*читает строку из tmp/server(это труба, куда кладут запросы клиенты до начала работы),
     режет её по переводам строки \n через strtok_r (на случай если два клиента
     зарегистрировались в одну миллисекунду)*/
    char *saveptr;
    char *line = strtok_r(buffer, "\n", &saveptr);
    while (line != NULL) {
        char tx_path[256], rx_path[256];
        if (sscanf(line, "REGISTER %255s %255s", tx_path, rx_path) == 2) { //вытаскивает пути
            int idx = register_new_client(tx_path, rx_path); //запрашивает регу
            /*Если регистрация успешна — добавляет tx_fd 
            нового клиента в набор наблюдения master_fds*/
            if (idx >= 0) {
                FD_SET(clients[idx].tx_fd, master_fds);
                if (clients[idx].tx_fd > *max_fd) {
                    *max_fd = clients[idx].tx_fd;
                }
            }
        }
        line = strtok_r(NULL, "\n", &saveptr);
    }
}
