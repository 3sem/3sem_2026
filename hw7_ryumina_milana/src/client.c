#include "client.h"

//Вспомогательные функции создания труб
void create_dir_for_fifo(const char *fifo_path) {
    char path_copy[256];
    snprintf(path_copy, sizeof(path_copy), "%s", fifo_path); //Копирует путь "tmp/client_23855/tx" во временную строку path_copy.
    char *slash = strrchr(path_copy, '/'); //находит последний символ / в строке (перед tx).
    if (slash) {
        *slash = '\0'; //Заменяет этот / на конец строки '\0' — получается просто "tmp/client_23855".
        mkdir(path_copy, 0755); //создаёт личную папку клиента (0755 означает права доступа:
        //владелец может всё, остальные могут читать и заходить
    }
}

int create_fifo(const char *path) {
    create_dir_for_fifo(path);
    if (mkfifo(path, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo");
        return -1;
    }
    return 0;
}
//------------------------------


int register_client(Client *client) {
    //Создаём две свои личные трубы
    if (create_fifo(client->tx_fifo) != 0) return -1;
    if (create_fifo(client->rx_fifo) != 0) return -1;

    //reg_fd — это файловый дескриптор («номерок») общей приёмной трубы сервера (tmp/server), через которую проходит регистрация.
    int reg_fd = open(SERVER_FIFO_PATH, O_WRONLY); //Клиент открывает общую трубу сервера только на запись (O_WRONLY
    if (reg_fd == -1) return -1;

    char msg[1024];
    snprintf(msg, sizeof(msg), "%s %s %s\n", CMD_REGISTER, client->tx_fifo, client->rx_fifo); //бросает туда визитку "REGISTER tmp/client_23855/tx tmp/client_23855/rx\n"
    if (write(reg_fd, msg, strlen(msg)) < 0) {
        close(reg_fd);
        return -1;
    }
    close(reg_fd);


    client->rx_fd = open(client->rx_fifo, O_RDONLY);  // Открываем RX для чтения (ждём ACK от сервера)
    if (client->rx_fd == -1) return -1;

    char ack[4] = {0};
    ssize_t n = read(client->rx_fd, ack, 3);
    if (n != 3 || strncmp(ack, RESP_ACK, 3) != 0) { // видим аск
        close(client->rx_fd);
        return -1;
    }

   
    client->tx_fd = open(client->tx_fifo, O_WRONLY);  // Открываем TX для отправки команд GET
    if (client->tx_fd == -1) {
        close(client->rx_fd);
        return -1;
    }
    return 0;
}


int send_get_command(Client *client, const char *filename) { //Запрос файла
    char cmd[512]; 
    snprintf(cmd, sizeof(cmd), "%s %s\n", CMD_GET, filename); //Склеивает строку "GET test_run/f1.txt\n"
    return (write(client->tx_fd, cmd, strlen(cmd)) < 0) ? -1 : 0; // и отправляет её в трубу tx_fd, за которой на сервере следит select()
}


//Приём и сохранение файла. 
//Здесь клиент получает от сервера посылку из двух частей: сначала размер, потом содержимое.
    int64_t file_size = 0;
int receive_file(Client *client, const char *orig_filename) {  
    if (read(client->rx_fd, &file_size, sizeof(file_size)) != sizeof(file_size)) return -1; //Читаем размер файла (знаем, что он ровно 8 байт, тк int64_t занимает ровно 8 байт)
    //1. Слева от != стоит результат работы функции read(...) — она возвращает сколько байт реально удалось прочитать из трубы.
    //2. Справа от != стоит sizeof(file_size) — то есть число 8 (сколько байт мы хотели прочитать, 
    //так как переменная file_size имеет тип int64_t и занимает 8 байт).

    if (file_size < 0) { //Проверяем, нашёлся ли файл на сервере
        printf("[%d] File '%s' not found on server.\n", client->pid, orig_filename);
        return -1;
    }


    //Формируем красивое имя для сохранения на диск---------------------
    const char *base = strrchr(orig_filename, '/'); //Если запрашивали "test_run/f1.txt",
    // strrchr находит /, и base становится указателем на "f1.txt" (без папки test_run/).
    //те отрезают чужую папку от имени файла, чтобы сохранить его прямо в текущую папку клиента:
    base = base ? base + 1 : orig_filename;

    char out_name[512];
    //К имени добавляется PID клиента (downloaded_23855_f1.txt), чтобы 20 параллельных клиентов не перезаписывали файлы друг друга.
    snprintf(out_name, sizeof(out_name), "downloaded_%d_%s", client->pid, base);
    int out_fd = open(out_name, O_WRONLY | O_CREAT | O_TRUNC, 0666); //дфайловый дескриптор нового обычного файла
    //на диске, в который клиент сохраняет скачанный с сервера файл.
    //flags O_WRONLY | O_CREAT | O_TRUNC означают: «открыть на запись, создать если файла нет, очистить до нуля если такой файл уже был».

    if (out_fd == -1) return -1;//------------------------------------------

    char buf[BUFFER_SIZE];
    int64_t received = 0;
    while (received < file_size) { //Перекачиваем байты из трубы в файл порциями по 4 КБ
        size_t to_read = (file_size - received > BUFFER_SIZE) ? BUFFER_SIZE : (file_size - received);
        ssize_t r = read(client->rx_fd, buf, to_read); //просим у read не больше file_size - received байт — ровно столько, сколько осталось до конца текущего файла.
        if (r <= 0) break;
        if (write(out_fd, buf, r) < 0) break;
        received += r;
    } // Когда received доходит до file_size, цикл завершается, выходной файл закрывается (close(out_fd)), и клиент готов запрашивать следующий файл.

    close(out_fd);
    printf("[%d] Saved %s (%ld bytes)\n", client->pid, out_name, received);
    return 0;
}
