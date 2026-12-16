#include "common.h"
#include "thread_pool.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int active;
    int used;
    int closing;
    int pending;
    int tx;
    int rx;
    char buf[LINE_SIZE];
    size_t len;
    pthread_mutex_t lock;
} Client;

typedef struct {
    Client* client;
    char filename[256];
} Request;

static Client clients[MAX_CLIENTS];
static ThreadPool* pool = NULL;
static volatile sig_atomic_t running = 1;

static void OnSignal(int sig)
{
    (void)sig;
    running = 0;
}

static void FreeClient(Client* c)
{
    close(c->tx);
    close(c->rx);
    c->used = 0;
}

static int ValidName(const char* name)
{
    return name[0] && name[0] != '.' && !strchr(name, '/');
}

static void SendFile(void* arg)
{
    Request* req = arg;
    Client* c = req->client;
    char path[512], header[64];
    snprintf(path, sizeof(path), "%s/%s", FILES_DIR, req->filename);

    pthread_mutex_lock(&c->lock);

    struct stat st;
    int fd = ValidName(req->filename) ? open(path, O_RDONLY) : -1;
    if (fd < 0 || fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        WriteAll(c->rx, "ERR no such file\n", 17);
    } else {
        int len = snprintf(header, sizeof(header), "OK %lld\n", (long long)st.st_size);
        WriteAll(c->rx, header, len);

        static __thread char buf[BUFFER_SIZE];
        long long left = st.st_size;
        while (left > 0) {
            ssize_t n = read(fd, buf, sizeof(buf));
            if (n <= 0)
                break;
            if (WriteAll(c->rx, buf, n) < 0)
                break;
            left -= n;
        }
    }
    if (fd >= 0)
        close(fd);

    c->pending--;
    if (c->closing && c->pending == 0)
        FreeClient(c);
    pthread_mutex_unlock(&c->lock);
    free(req);
}

static void* SendFileThread(void* arg)
{
    SendFile(arg);
    return NULL;
}

static void StartRequest(Client* c, const char* filename)
{
    Request* req = malloc(sizeof(Request));
    if (!req)
        return;
    req->client = c;
    snprintf(req->filename, sizeof(req->filename), "%s", filename);

    pthread_mutex_lock(&c->lock);
    c->pending++;
    pthread_mutex_unlock(&c->lock);

    if (pool) {
        ThreadPoolAdd(pool, SendFile, req);
    } else {
        pthread_t thread;
        if (pthread_create(&thread, NULL, SendFileThread, req) == 0)
            pthread_detach(thread);
        else
            SendFile(req);
    }
}

static int IsFifo(const char* path)
{
    struct stat st;
    return lstat(path, &st) == 0 && S_ISFIFO(st.st_mode);
}

static void RegisterClient(const char* line, fd_set* master)
{
    char tx_path[LINE_SIZE], rx_path[LINE_SIZE];
    if (sscanf(line, "REGISTER %511s %511s", tx_path, rx_path) != 2)
        return;
    if (!IsFifo(tx_path) || !IsFifo(rx_path))
        return;

    int rx = open(rx_path, O_RDWR | O_NONBLOCK);
    if (rx < 0)
        return;

    Client* c = NULL;
    for (int i = 0; i < MAX_CLIENTS && !c; i++) {
        pthread_mutex_lock(&clients[i].lock);
        if (!clients[i].used)
            c = &clients[i];
        else
            pthread_mutex_unlock(&clients[i].lock);
    }
    if (!c) {
        WriteAll(rx, "ERR too many clients\n", 21);
        close(rx);
        return;
    }

    int tx = open(tx_path, O_RDWR | O_NONBLOCK);
    if (tx < 0) {
        pthread_mutex_unlock(&c->lock);
        close(rx);
        return;
    }

    c->used = 1;
    c->active = 1;
    c->closing = 0;
    c->tx = tx;
    c->rx = rx;
    c->len = 0;
    c->pending = 0;
    pthread_mutex_unlock(&c->lock);

    FD_SET(tx, master);
    WriteAll(rx, "ACK\n", 4);
    printf("client %ld registered: %s %s\n", (long)(c - clients), tx_path, rx_path);
}

static void ByeClient(Client* c, fd_set* master)
{
    FD_CLR(c->tx, master);
    c->active = 0;
    pthread_mutex_lock(&c->lock);
    c->closing = 1;
    if (c->pending == 0)
        FreeClient(c);
    pthread_mutex_unlock(&c->lock);
    printf("client %ld left\n", (long)(c - clients));
}

static void HandleLine(Client* c, const char* line, fd_set* master)
{
    char filename[256];
    if (sscanf(line, "GET %255s", filename) == 1)
        StartRequest(c, filename);
    else if (!strcmp(line, "BYE"))
        ByeClient(c, master);
}

static void ReadLines(int fd, char* buf, size_t* len, Client* c, fd_set* master)
{
    ssize_t n = read(fd, buf + *len, LINE_SIZE - 1 - *len);
    if (n <= 0)
        return;
    *len += n;

    char* start = buf;
    char* nl;
    while ((nl = memchr(start, '\n', buf + *len - start))) {
        *nl = '\0';
        if (c)
            HandleLine(c, start, master);
        else
            RegisterClient(start, master);
        start = nl + 1;
        if (c && !c->active)
            return;
    }

    *len = buf + *len - start;
    memmove(buf, start, *len);
    if (*len == LINE_SIZE - 1)
        *len = 0;
}

int main(int argc, char* argv[])
{
    int threads = argc > 1 ? atoi(argv[1]) : 4;
    if (argc > 2 || threads < 0) {
        fprintf(stderr, "usage: %s [pool_size]   (0 = new thread for every request)\n", argv[0]);
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = OnSignal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    sigset_t blocked, wait_mask;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &blocked, &wait_mask);

    for (int i = 0; i < MAX_CLIENTS; i++)
        pthread_mutex_init(&clients[i].lock, NULL);

    if (mkfifo(REGISTER_FIFO, 0666) < 0 && errno != EEXIST) {
        perror("mkfifo");
        return 1;
    }
    int reg = open(REGISTER_FIFO, O_RDWR | O_NONBLOCK);
    if (reg < 0) {
        perror("open register fifo");
        return 1;
    }

    if (threads > 0)
        pool = ThreadPoolCreate(threads);
    printf("server started, %s\n", pool ? "thread pool" : "thread per request");
    if (pool)
        printf("pool size %d\n", threads);
    fflush(stdout);

    fd_set master;
    FD_ZERO(&master);
    FD_SET(reg, &master);
    char reg_buf[LINE_SIZE];
    size_t reg_len = 0;

    while (running) {
        fd_set ready = master;
        int maxfd = reg;
        for (int i = 0; i < MAX_CLIENTS; i++)
            if (clients[i].active && clients[i].tx > maxfd)
                maxfd = clients[i].tx;

        if (pselect(maxfd + 1, &ready, NULL, NULL, NULL, &wait_mask) < 0) {
            if (errno == EINTR)
                continue;
            perror("select");
            break;
        }

        if (FD_ISSET(reg, &ready))
            ReadLines(reg, reg_buf, &reg_len, NULL, &master);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client* c = &clients[i];
            if (c->active && FD_ISSET(c->tx, &ready))
                ReadLines(c->tx, c->buf, &c->len, c, &master);
        }
        fflush(stdout);
    }

    if (pool)
        ThreadPoolDestroy(pool);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].used)
            FreeClient(&clients[i]);
        pthread_mutex_destroy(&clients[i].lock);
    }
    close(reg);
    unlink(REGISTER_FIFO);
    printf("server stopped\n");
    return 0;
}
