#include "func_common.h"

#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/wait.h>

#define MSG_DATA_MAX 8000
#define MSG_DATA 1
#define MSG_END  2
#define MSG_ACK  3

struct Message {
    long type;
    size_t size;
    char data[MSG_DATA_MAX];
};

int main(int argc, char **argv)
{
    check_args(argc, argv);
    size_t buf_size = parse_buffer_size(argv[3]);

    size_t file_size;
    char *input = read_file(argv[1], &file_size);
    char *output = malloc(file_size ? file_size : 1);
    if (!output) {
        perror("malloc");
        return 1;
    }

    int qid = msgget(IPC_PRIVATE, IPC_CREAT | 0600);
    if (qid == -1) {
        perror("msgget");
        return 1;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return 1;
    }

    if (pid == 0) {
        struct Message msg;
        size_t offset = 0;

        for (;;) {
            if (msgrcv(qid, &msg, sizeof(msg) - sizeof(long), 0, 0) == -1) {
                if (errno == EINTR)
                    continue;
                perror("msgrcv");
                _exit(1);
            }

            if (msg.type == MSG_END)
                break;

            if (msg.type == MSG_DATA) {
                memcpy(output + offset, msg.data, msg.size);
                offset += msg.size;
            }
        }

        msg.type = MSG_ACK;
        msg.size = 0;
        if (msgsnd(qid, &msg, sizeof(msg.size), 0) == -1) {
            perror("msgsnd ACK");
            _exit(1);
        }

        save_file(argv[2], output, offset);
        free(input);
        free(output);
        _exit(0);
    }

    struct timespec start, finish;
    clock_gettime(CLOCK_MONOTONIC, &start);

    struct Message msg;
    size_t offset = 0;

    while (offset < file_size) {
        size_t block = file_size - offset;
        if (block > buf_size)
            block = buf_size;

        size_t sent = 0;
        while (sent < block) {
            size_t part = block - sent;
            if (part > MSG_DATA_MAX)
                part = MSG_DATA_MAX;

            msg.type = MSG_DATA;
            msg.size = part;
            memcpy(msg.data, input + offset + sent, part);

            if (msgsnd(qid, &msg, sizeof(msg.size) + part, 0) == -1) {
                if (errno == EINTR)
                    continue;
                perror("msgsnd DATA");
                return 1;
            }
            sent += part;
        }
        offset += block;
    }

    msg.type = MSG_END;
    msg.size = 0;
    if (msgsnd(qid, &msg, sizeof(msg.size), 0) == -1) {
        perror("msgsnd END");
        return 1;
    }

    if (msgrcv(qid, &msg, sizeof(msg) - sizeof(long), MSG_ACK, 0) == -1) {
        perror("msgrcv ACK");
        return 1;
    }

    clock_gettime(CLOCK_MONOTONIC, &finish);
    printf("Message queue transfer time: %.6f seconds\n",
           elapsed_seconds(start, finish));

    int status;
    waitpid(pid, &status, 0);
    msgctl(qid, IPC_RMID, NULL);
    free(input);
    free(output);

    return (!WIFEXITED(status) || WEXITSTATUS(status) != 0);
}
