#include "func_common.h"

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

 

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

    char data_fifo[128], ack_fifo[128];
    snprintf(data_fifo, sizeof(data_fifo), "/tmp/ipc_data_%ld", (long)getpid());
    snprintf(ack_fifo, sizeof(ack_fifo), "/tmp/ipc_ack_%ld", (long)getpid());

    if (mkfifo(data_fifo, 0600) == -1 || mkfifo(ack_fifo, 0600) == -1) {
        perror("mkfifo");
        return 1;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        unlink(data_fifo);
        unlink(ack_fifo);
        return 1;
    }

    if (pid == 0) {
        int in = open(data_fifo, O_RDONLY);
        if (in == -1) {
            perror("open data FIFO");
            _exit(1);
        }

        int ack = open(ack_fifo, O_WRONLY);
        if (ack == -1) {
            perror("open ack FIFO");
            _exit(1);
        }

        size_t offset = 0;

        for (;;) {
            size_t chunk;
            read_all(in, &chunk, sizeof(chunk));

            if (chunk == 0)
                break;

            read_all(in, output + offset, chunk);
            offset += chunk;
        }

        char done = 1;
        write_all(ack, &done, sizeof(done));
        close(in);
        close(ack);

        save_file(argv[2], output, offset);
        free(input);
        free(output);
        _exit(0);
    }

    /* Open data first: the child is waiting on its read end. */
    int out = open(data_fifo, O_WRONLY);
    if (out == -1) {
        perror("open data FIFO");
        return 1;
    }

    /* The child opens the ACK FIFO after opening the data FIFO. */
    int ack = open(ack_fifo, O_RDONLY);
    if (ack == -1) {
        perror("open ack FIFO");
        return 1;
    }

    struct timespec start, finish;
    clock_gettime(CLOCK_MONOTONIC, &start);

    size_t offset = 0;
    while (offset < file_size) {
        size_t chunk = file_size - offset;
        if (chunk > buf_size)
            chunk = buf_size;

        write_all(out, &chunk, sizeof(chunk));
        write_all(out, input + offset, chunk);
        offset += chunk;
    }

    size_t end = 0;
    write_all(out, &end, sizeof(end));

    char done;
    read_all(ack, &done, sizeof(done));

    clock_gettime(CLOCK_MONOTONIC, &finish);
    printf("Named FIFO transfer time: %.6f seconds\n",
           elapsed_seconds(start, finish));

    close(out);
    close(ack);

    int status;
    waitpid(pid, &status, 0);

    unlink(data_fifo);
    unlink(ack_fifo);
    free(input);
    free(output);

    return (!WIFEXITED(status) || WEXITSTATUS(status) != 0);
}
