#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <pthread.h>
#include <signal.h>

typedef struct {
    int tx, rx;
    int busy;
    char tx_path[256], rx_path[256];
} Client;

typedef struct {
    Client *client;
    char name[256];
} Request;

static Client clients[CLIENTS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static volatile sig_atomic_t running = 1;

static void stop(int sig)
{
    (void)sig;
    running = 0;
}

/* A broken pipe must fail only the current reply, not the server. */
static int write_reply(int fd, const void *data, size_t size)
{
    if (write_all(fd, data, size) == 0) return 0;
    if (errno == EPIPE)
        fprintf(stderr, "Client disconnected (EPIPE)\n");
    else
        perror("write");
    return -1;
}

static void *send_file(void *arg)
{
    Request *req = arg;
    Client *c = req->client;
    int fd = -1;
    if (!strchr(req->name, '/') && strcmp(req->name, ".") &&
        strcmp(req->name, ".."))
        fd = open(req->name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
    struct stat st;
    int64_t size = -1;
    if (fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
        size = st.st_size;

    if (write_reply(c->rx, &size, sizeof(size)) == 0 && size >= 0) {
        char buf[4096];
        while (size > 0) {
            size_t want = size < (int64_t)sizeof(buf) ? (size_t)size : sizeof(buf);
            ssize_t n = read(fd, buf, want);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0 || write_reply(c->rx, buf, (size_t)n) < 0) break;
            size -= n;
        }
    }
    if (fd >= 0) close(fd);
    pthread_mutex_lock(&lock);
    c->busy = 0;
    pthread_mutex_unlock(&lock);
    free(req);
    return NULL;
}

#define WORKERS 8
static Request *queue[CLIENTS];
static int head, tail, count;
static pthread_cond_t available = PTHREAD_COND_INITIALIZER;

static void *worker(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&lock);
        while (!count)
            pthread_cond_wait(&available, &lock);
        Request *req = queue[head];
        head = (head + 1) % CLIENTS;
        count--;
        pthread_mutex_unlock(&lock);
        send_file(req);
    }
    return NULL;
}

static int open_fifo(const char *path)
{
    int fd = open(path, O_RDWR | O_NOFOLLOW);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) < 0 || !S_ISFIFO(st.st_mode) || fd >= FD_SETSIZE)) {
        close(fd);
        return -1;
    }
    return fd;
}

static void register_client(char *msg)
{
    char tx[256], rx[256], extra;
    if (sscanf(msg, "REGISTER %255s %255s %c", tx, rx, &extra) != 2 ||
        !strcmp(tx, rx) || !strcmp(tx, CONTROL) || !strcmp(rx, CONTROL)) return;
    int slot = -1;
    for (int i = 0; i < CLIENTS; i++) {
        if (clients[i].tx < 0) { if (slot < 0) slot = i; }
        else if (!strcmp(tx, clients[i].tx_path) || !strcmp(rx, clients[i].rx_path) ||
                 !strcmp(tx, clients[i].rx_path) || !strcmp(rx, clients[i].tx_path)) return;
    }
    int out = open_fifo(rx);
    if (out < 0) return;
    int in = slot < 0 ? -1 : open_fifo(tx);
    if (in < 0) {
        write_reply(out, "ERR", 3);
        close(out);
        return;
    }
    struct stat a, b;
    if (fstat(in, &a) < 0 || fstat(out, &b) < 0 ||
        (a.st_dev == b.st_dev && a.st_ino == b.st_ino)) {
        close(in); close(out); return;
    }
    Client *c = &clients[slot];
    c->tx = in; c->rx = out; c->busy = 0;
    strcpy(c->tx_path, tx); strcpy(c->rx_path, rx);
    if (write_reply(out, "ACK", 3) < 0) {
        close(in); close(out);
        c->tx = -1;
    }
}

int main(void)
{
    struct sigaction ignore = {0};
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    if (sigaction(SIGPIPE, &ignore, NULL) < 0) {
        perror("sigaction SIGPIPE");
        return 1;
    }

    umask(077);
    if (mkfifo(CONTROL, 0600) < 0) { perror("mkfifo"); return 1; }
    int control = open_fifo(CONTROL);
    if (control < 0) { unlink(CONTROL); return 1; }
    for (int i = 0; i < CLIENTS; i++) clients[i].tx = -1;
    struct sigaction sa = {0};
    sa.sa_handler = stop;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    for (int i = 0; i < WORKERS; i++) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, worker, NULL) != 0) {
            fprintf(stderr, "Cannot create worker\n");
            close(control);
            unlink(CONTROL);
            return 1;
        }
        pthread_detach(thread);
    }
    puts("Server started");

    while (running) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(control, &set);
        int max = control;
        pthread_mutex_lock(&lock);
        for (int i = 0; i < CLIENTS; i++) {
            Client *c = &clients[i];
            if (c->tx >= 0 && !c->busy) {
                FD_SET(c->tx, &set);
                if (c->tx > max) max = c->tx;
            }
        }
        pthread_mutex_unlock(&lock);
        struct timeval timeout = {0, 100000};
        int ready = select(max + 1, &set, NULL, NULL, &timeout);
        if (ready < 0) { if (errno == EINTR) continue; perror("select"); break; }
        if (!ready) continue;
        char msg[MESSAGE];
        if (FD_ISSET(control, &set) && read_all(control, msg, sizeof(msg)) == 0) {
            msg[MESSAGE-1] = 0;
            register_client(msg);
        }
        for (int i = 0; i < CLIENTS; i++) {
            Client *c = &clients[i];
            if (c->tx < 0 || !FD_ISSET(c->tx, &set)) continue;
            if (read_all(c->tx, msg, sizeof(msg)) < 0) continue;
            msg[MESSAGE-1] = 0;
            if (!strcmp(msg, "QUIT")) {
                close(c->tx); close(c->rx); c->tx = -1;
                continue;
            }
            Request *req = malloc(sizeof(*req));
            if (!req || sscanf(msg, "GET %255s", req->name) != 1) {
                free(req);
                int64_t error = -1;
                write_reply(c->rx, &error, sizeof(error));
                continue;
            }
            req->client = c;
            pthread_mutex_lock(&lock);
            c->busy = 1;
            queue[tail] = req;
            tail = (tail + 1) % CLIENTS;
            count++;
            pthread_cond_signal(&available);
            pthread_mutex_unlock(&lock);
        }
    }
    unlink(CONTROL);
    close(control);
    /* Process exit closes remaining descriptors and terminates workers. */
    return 0;
}
