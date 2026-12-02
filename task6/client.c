#include "common.h"

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printf("Использование: %s \"<КОМАНДА>\"\n", argv[0]);
        return 1;
    }

    int resp_fd = open(FIFO_RESP, O_RDONLY | O_NONBLOCK);
    int cmd_fd = open(FIFO_CMD, O_WRONLY);
    if (cmd_fd == -1) {
        perror("Ошибка подключения к демону");
        if (resp_fd != -1) close(resp_fd);
        return 1;
    }

    ssize_t w = write(cmd_fd, argv[1], strlen(argv[1]));
    (void)w;
    close(cmd_fd);

    usleep(60000); 

    if (resp_fd != -1) {
        char *buf = calloc(1, RESP_BUF);
        ssize_t n = read(resp_fd, buf, RESP_BUF - 1);
        if (n > 0) {
            printf("%s", buf);
        }
        free(buf);
        close(resp_fd);
    }
    return 0;
}

