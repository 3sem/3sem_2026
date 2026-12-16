#include "common.h"
#include <pthread.h>
#include <sys/select.h>

typedef struct {
    int tx, rx, busy, closing;
    pthread_t thread;
    size_t used;
    time_t active;
    char line[LINE], pending[LINE];
} Client;
typedef struct { int slot, rx; char name[256]; } Job;

static Client clients[LIMIT];
static int root = -1, command = -1, done[2] = {-1, -1};
static char command_path[4096];
static volatile sig_atomic_t stopping;
static void stop(int sig) { (void)sig; stopping = 1; }

static void disconnect(int i)
{
    close(clients[i].tx);
    close(clients[i].rx);
    clients[i] = (Client){.tx = -1, .rx = -1};
}

static void *transfer(void *ptr)
{
    Job *j = ptr;
    char buf[65536], header[LINE];
    struct stat st;
    int fd = openat(root, j->name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    int error = fd < 0 ? errno : 0;
    if (!error && fstat(fd, &st)) error = errno;
    if (!error && !S_ISREG(st.st_mode)) error = EINVAL;
    if (error) {
        snprintf(header, sizeof(header), "ERR %d\n", error);
        send_all(j->rx, header, strlen(header));
    } else {
        snprintf(header, sizeof(header), "OK %ju\n", (uintmax_t)st.st_size);
        uintmax_t left = (uintmax_t)st.st_size;
        if (!send_all(j->rx, header, strlen(header))) {
            while (left) {
                size_t size = left < sizeof(buf) ? (size_t)left : sizeof(buf);
                ssize_t n = read(fd, buf, size);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0 || send_all(j->rx, buf, (size_t)n)) break;
                left -= (size_t)n;
            }
        }
    }
    if (fd >= 0) close(fd);
    unsigned char slot = (unsigned char)j->slot;
    while (write(done[1], &slot, 1) < 0 && errno == EINTR) {}
    free(j);
    return NULL;
}

static void register_client(const char *line)
{
    char txpath[200], rxpath[200], extra;
    if (sscanf(line, "REGISTER %199s %199s %c", txpath, rxpath, &extra) != 2) return;
    int tx = fifo_open(txpath), rx = fifo_open(rxpath), slot = -1;
    struct stat a, b;
    if (tx < 0 || rx < 0 || tx >= FD_SETSIZE || rx >= FD_SETSIZE) goto reject;
    if (fstat(tx, &a) || fstat(rx, &b) || (a.st_dev == b.st_dev && a.st_ino == b.st_ino)) goto reject;
    for (int i = 0; i < LIMIT; ++i) {
        if (clients[i].tx < 0) { if (slot < 0) slot = i; continue; }
        struct stat other;
        if (fstat(clients[i].tx, &other) == 0 && a.st_dev == other.st_dev && a.st_ino == other.st_ino) goto reject;
    }
    if (slot < 0) goto reject;
    /* Короткий ACK не может заполнить пустой FIFO нового клиента. */
    if (write(rx, "ACK\n", 4) != 4) goto reject;
    clients[slot] = (Client){.tx = tx, .rx = rx, .active = time(NULL)};
    return;
reject:
    if (rx >= 0) {
        if (write(rx, "ERR registration\n", 17) < 0) perror("registration reply");
        close(rx);
    }
    if (tx >= 0) close(tx);
}

static void request(int i, const char *line)
{
    Client *c = &clients[i];
    c->active = time(NULL);
    if (!strcmp(line, "QUIT")) { c->closing = 1; return; }
    if (c->busy) {
        if (*c->pending) c->closing = 1;
        else strcpy(c->pending, line);
        return;
    }
    if (strncmp(line, "GET ", 4) || !filename_ok(line + 4)) {
        if (write(c->rx, "ERR request\n", 12) != 12) c->closing = 1;
        return;
    }
    Job *j = malloc(sizeof(*j));
    if (!j) { c->closing = 1; return; }
    *j = (Job){.slot = i, .rx = c->rx};
    strcpy(j->name, line + 4);
    int error = pthread_create(&c->thread, NULL, transfer, j);
    if (error) { free(j); c->closing = 1; }
    else c->busy = 1;
}

static void consume(int fd, char *line, size_t *used, int client)
{
    char buf[LINE];
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n <= 0) return;
    for (ssize_t k = 0; k < n; ++k) {
        if (buf[k] == '\n') {
            if (*used < LINE) {
                line[*used] = 0;
                if (client < 0) register_client(line); else request(client, line);
            }
            *used = 0;
        } else if (*used < LINE - 1) line[(*used)++] = buf[k];
        else *used = LINE; /* До конца слишком длинной строки ничего не исполняем. */
    }
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "Usage: %s files_directory command_fifo\n", argv[0]); return 1; }
    if (strlen(argv[2]) >= sizeof(command_path)) return 1;
    strcpy(command_path, argv[2]);
    root = open(argv[1], O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) fail("open directory");
    if (mkfifo(command_path, 0600)) fail("mkfifo (choose a new path)");
    command = fifo_open(command_path);
    if (command < 0 || command >= FD_SETSIZE || pipe(done)) {
        unlink(command_path); fail("IPC");
    }
    if (done[0] >= FD_SETSIZE || fcntl(done[0], F_SETFL, O_NONBLOCK) < 0) {
        unlink(command_path); fail("notification pipe");
    }
    for (int i = 0; i < LIMIT; ++i) clients[i].tx = clients[i].rx = -1;
    struct sigaction sa = {.sa_handler = stop};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    char line[LINE]; size_t used = 0;
    printf("READY %s\n", command_path); fflush(stdout);
    while (!stopping) {
        fd_set readset;
        FD_ZERO(&readset); FD_SET(command, &readset); FD_SET(done[0], &readset);
        int maxfd = command > done[0] ? command : done[0];
        for (int i = 0; i < LIMIT; ++i) if (clients[i].tx >= 0) {
            FD_SET(clients[i].tx, &readset);
            if (clients[i].tx > maxfd) maxfd = clients[i].tx;
        }
        struct timeval timeout = {1, 0};
        int n = select(maxfd + 1, &readset, NULL, NULL, &timeout);
        if (n < 0) { if (errno == EINTR) continue; perror("select"); break; }
        if (FD_ISSET(done[0], &readset)) {
            unsigned char completed[LIMIT];
            ssize_t count = read(done[0], completed, sizeof(completed));
            for (ssize_t k = 0; k < count; ++k) {
                int i = completed[k];
                pthread_join(clients[i].thread, NULL);
                clients[i].busy = 0; clients[i].active = time(NULL);
                if (*clients[i].pending && !clients[i].closing) {
                    char pending[LINE];
                    strcpy(pending, clients[i].pending); clients[i].pending[0] = 0;
                    request(i, pending);
                }
            }
        }
        /* Обрабатываем старых клиентов до новых регистраций. */
        for (int i = 0; i < LIMIT; ++i) if (clients[i].tx >= 0) {
            if (FD_ISSET(clients[i].tx, &readset))
                consume(clients[i].tx, clients[i].line, &clients[i].used, i);
            if (!clients[i].busy && (clients[i].closing || time(NULL) - clients[i].active >= 30)) disconnect(i);
        }
        if (FD_ISSET(command, &readset)) consume(command, line, &used, -1);
    }
    for (int i = 0; i < LIMIT; ++i) if (clients[i].tx >= 0) {
        if (clients[i].busy) pthread_join(clients[i].thread, NULL);
        disconnect(i);
    }
    close(command); close(root); close(done[0]); close(done[1]);
    unlink(command_path);
    return 0;
}
