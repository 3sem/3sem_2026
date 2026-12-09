#include "shared_memory.h"
#include <string.h>
#include <errno.h>

SharedData *sh_data = NULL;

static int set_sigaction(int signal, void (*handler)(int)) {
    struct sigaction sa = {};

    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;

    return sigaction(signal, &sa, NULL);
}

// указывает компилятору, что параметр может быть неиспользуемым
void sig_exit_handler(int sig __attribute__((unused))) {
    if (sh_data == NULL) {
        return;
    }

    sh_data->consumer_ended = CONS_END_SUCC;

    set_sigaction(SIG_CONSUMER, SIG_IGN);
}

void producer_handler(int sig __attribute__((unused)), siginfo_t *info, void *ucontext __attribute__((unused))) {
    if (sh_data == NULL || info == NULL) {
        return;
    }

    int chunk_num = info->si_value.sival_int;

    if (chunk_num < 0 || chunk_num >= CHUNKS) {
        fprintf(stderr, "producer_handler: invalid chunk number %d\n", chunk_num);
        sh_data->producer_ended = PROD_END_FAIL;
        return;
    }

    ssize_t curr_size = 0;

    do {
        curr_size = read(sh_data->fd_in, sh_data->producer_chunks[chunk_num], CHUNK_SIZE);
        sh_data->attempts++;
    } while (curr_size == 0 && sh_data->bytes_read < sh_data->file_size &&
            sh_data->attempts < MAX_ATTEMPTS - 1);

    if (curr_size > 0) {
        sh_data->consumer_chunks[chunk_num].chunk_size = (size_t)curr_size;
        sh_data->bytes_read += (size_t)curr_size;

        union sigval sv = {};
        sv.sival_int = chunk_num;
        if (sigqueue(sh_data->pid, SIG_CONSUMER, sv) == -1) {
        // Просто пишем фиксированную строку. Не форматируем errno.
        const char msg[] = "sigqueue to consumer failed\n";
        write(STDERR_FILENO, msg, sizeof(msg) - 1);
        sh_data->producer_ended = PROD_END_FAIL;
        return;
        }
    } else {

        if (sh_data->bytes_read == sh_data->file_size) {
            sh_data->producer_ended = PROD_END_SUCC;
        } else {
            fprintf(stderr, "producer_handler: read error\n");
            sh_data->producer_ended = PROD_END_FAIL;
        }

        set_sigaction(SIG_PRODUCER, SIG_IGN);

        return;
    }
}

void consumer_handler(int sig __attribute__((unused)), siginfo_t *info, void *ucontext __attribute__((unused))) {
    if (sh_data == NULL || info == NULL) {
        return;
    }

    int chunk_num = info->si_value.sival_int;

    if (chunk_num < 0 || chunk_num >= CHUNKS) {
        fprintf(stderr, "consumer_handler: invalid chunk number %d\n", chunk_num);
        sh_data->consumer_ended = CONS_END_FAIL;
        return;
    }

    size_t      bytes_to_write   = sh_data->consumer_chunks[chunk_num].chunk_size;
    const char *buf_ptr          = sh_data->consumer_chunks[chunk_num].chunk;

    size_t bytes_written_total = 0;

    while (bytes_written_total < bytes_to_write) {
        ssize_t n = write(sh_data->fd_out, buf_ptr + bytes_written_total, bytes_to_write - bytes_written_total);

        if (n == -1) {
            fprintf(stderr, "write: %s\n", strerror(errno));
            sh_data->consumer_ended = CONS_END_FAIL;

            set_sigaction(SIG_CONSUMER, SIG_IGN);

            return;
        }

        bytes_written_total += (size_t)n;
    }

    // Прибавляем количество записанных байт к общему счетчику
    sh_data->bytes_written += bytes_written_total;

    // Если записали весь файл целиком — завершаем работу и будим родителя сигналом SIG_EXIT
    if (sh_data->bytes_written == sh_data->file_size) {
        sh_data->consumer_ended = CONS_END_SUCC;
        set_sigaction(SIG_CONSUMER, SIG_IGN);

        if (kill(sh_data->ppid, SIG_EXIT) == -1) {
            const char msg[] = "kill SIG_EXIT failed\n";
            write(STDERR_FILENO, msg, sizeof(msg) - 1);
            sh_data->consumer_ended = CONS_END_FAIL;
        }
        return;
    }

    // Если файл записан еще не весь — возвращаем пустой чанк родителю
    union sigval sv = {};
    sv.sival_int = chunk_num;

    if (sigqueue(sh_data->ppid, SIG_PRODUCER, sv) == -1) {
        fprintf(stderr, "sigqueue to producer: %s\n", strerror(errno));
        sh_data->consumer_ended = CONS_END_FAIL;

        return;
    }
}
