#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define TIMEOUT_MS 30000

typedef struct {
    int id;
    int requests;
    const char* filename;
    long long bytes;
    double max_latency;
    int errors;
} ClientArg;

static double Now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int Download(int tx, int rx, const char* filename, FILE* save, long long* bytes)
{
    char line[LINE_SIZE];
    int len = snprintf(line, sizeof(line), "GET %s\n", filename);
    if (WriteAll(tx, line, len) < 0)
        return -1;

    if (ReadLine(rx, line, sizeof(line), TIMEOUT_MS) < 0)
        return -1;
    long long size;
    if (sscanf(line, "OK %lld", &size) != 1) {
        fprintf(stderr, "server: %s\n", line);
        return -1;
    }

    static __thread char buf[BUFFER_SIZE];
    while (size > 0) {
        size_t part = size < BUFFER_SIZE ? size : BUFFER_SIZE;
        if (ReadExact(rx, buf, part, TIMEOUT_MS) < 0)
            return -1;
        if (save)
            fwrite(buf, 1, part, save);
        size -= part;
        *bytes += part;
    }
    return 0;
}

static void* Routine(void* args)
{
    ClientArg* arg = args;
    char tx_path[128], rx_path[128];
    snprintf(tx_path, sizeof(tx_path), "/tmp/fifo_client_%d_%d_tx", getpid(), arg->id);
    snprintf(rx_path, sizeof(rx_path), "/tmp/fifo_client_%d_%d_rx", getpid(), arg->id);
    mkfifo(tx_path, 0600);
    mkfifo(rx_path, 0600);

    int tx = open(tx_path, O_RDWR);
    int rx = open(rx_path, O_RDWR);
    int reg = open(REGISTER_FIFO, O_WRONLY | O_NONBLOCK);
    char line[LINE_SIZE];

    if (reg < 0) {
        fprintf(stderr, "server is not running\n");
        arg->errors = arg->requests;
        goto out;
    }

    int len = snprintf(line, sizeof(line), "REGISTER %s %s\n", tx_path, rx_path);
    WriteAll(reg, line, len);
    close(reg);

    if (ReadLine(rx, line, sizeof(line), TIMEOUT_MS) < 0 || strcmp(line, "ACK")) {
        fprintf(stderr, "client %d: registration failed\n", arg->id);
        arg->errors = arg->requests;
        goto out;
    }

    for (int i = 0; i < arg->requests; i++) {
        FILE* save = NULL;
        if (i == 0) {
            char save_path[512];
            snprintf(save_path, sizeof(save_path), "downloads/%d_%s", arg->id, arg->filename);
            save = fopen(save_path, "wb");
        }

        double start = Now();
        if (Download(tx, rx, arg->filename, save, &arg->bytes) < 0)
            arg->errors++;
        double latency = Now() - start;
        if (latency > arg->max_latency)
            arg->max_latency = latency;

        if (save)
            fclose(save);
    }
    WriteAll(tx, "BYE\n", 4);

out:
    close(tx);
    close(rx);
    unlink(tx_path);
    unlink(rx_path);
    return NULL;
}

int main(int argc, char* argv[])
{
    if (argc != 4) {
        fprintf(stderr, "usage: %s <clients> <requests_per_client> <file>\n", argv[0]);
        return 1;
    }

    int clients = atoi(argv[1]);
    int requests = atoi(argv[2]);
    if (clients < 1 || clients > MAX_CLIENTS || requests < 1) {
        fprintf(stderr, "clients must be 1..%d, requests >= 1\n", MAX_CLIENTS);
        return 1;
    }
    mkdir("downloads", 0755);

    pthread_t threads[MAX_CLIENTS];
    ClientArg args[MAX_CLIENTS];
    double start = Now();

    for (int i = 0; i < clients; i++) {
        args[i] = (ClientArg){i, requests, argv[3], 0, 0, 0};
        pthread_create(&threads[i], NULL, Routine, &args[i]);
    }

    long long bytes = 0;
    int errors = 0;
    double max_latency = 0;
    for (int i = 0; i < clients; i++) {
        pthread_join(threads[i], NULL);
        bytes += args[i].bytes;
        errors += args[i].errors;
        if (args[i].max_latency > max_latency)
            max_latency = args[i].max_latency;
    }
    double time = Now() - start;

    printf("clients %d, requests %d, errors %d\n", clients, clients * requests, errors);
    printf("time %.3f s, %.1f MB/s, %.0f requests/s, max latency %.1f ms\n", time,
           bytes / time / 1e6, clients * requests / time, max_latency * 1000);
    return errors ? 1 : 0;
}
