/*
 * Задание 7. Передача файлов через FIFO, select и потоки.
 * Сборка: gcc -std=c11 -Wall -Wextra -pthread fifo_files.c -o fifo_files
 *
 * Терминал 1: mkdir -p shared; printf 'Проверка\n' > shared/demo.txt
 *             ./fifo_files server control.fifo shared
 * Терминал 2: ./fifo_files client control.fifo demo.txt copy.txt
 *             cmp shared/demo.txt copy.txt
 *
 * Для проверки двух клиентов надо запустить две команды client с разными копиями.
 * Сервер останавливается по Ctrl+C. Имена файлов на сервере — без путей.
 */
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { CLIENTS = 64, MESSAGE = 256, TIMEOUT = 10000 };
struct client { int tx, rx; pid_t worker; };
struct job { int rx, directory; char name[MESSAGE]; };
static volatile sig_atomic_t stopped;

static void stop(int sig)
{
    (void)sig;
    stopped = 1;
}

/* Читаем или пишем ровно size байт. При заполнении FIFO ждёт только поток. */
static int transfer(int fd, void *data, size_t size, int writing)
{
    char *bytes = data;
    while (size && !stopped) {
        ssize_t count = writing ? write(fd, bytes, size) : read(fd, bytes, size);
        if (count > 0) {
            bytes += count;
            size -= (size_t)count;
        } else if (count < 0 && errno == EINTR) {
            continue;
        } else if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd ready = {.fd = fd, .events = writing ? POLLOUT : POLLIN};
            int result = poll(&ready, 1, TIMEOUT);
            if (result > 0 || (result < 0 && errno == EINTR))
                continue;
            return -1;
        } else {
            return -1;
        }
    }
    return size ? -1 : 0;
}

static int open_fifo(const char *path, int mode)
{
    int fd = open(path, mode | O_NONBLOCK | O_NOFOLLOW);
    struct stat info;
    if (fd >= 0 && (fstat(fd, &info) < 0 || !S_ISFIFO(info.st_mode))) {
        close(fd);
        return -1;
    }
    return fd;
}

static int valid_name(const char *name)
{
    return *name && !strchr(name, '/') && strcmp(name, ".") && strcmp(name, "..");
}

static void *send_file(void *argument)
{
    struct job *job = argument;
    int file = valid_name(job->name) ?
        openat(job->directory, job->name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW) : -1;
    struct stat info;
    int64_t size = -1;
    if (file >= 0 && fstat(file, &info) == 0 && S_ISREG(info.st_mode))
        size = info.st_size;

    int failed = transfer(job->rx, &size, sizeof(size), 1) < 0;
    char buffer[8192];
    while (!failed && size > 0) {
        size_t count = size < (int64_t)sizeof(buffer) ? (size_t)size : sizeof(buffer);
        failed = transfer(file, buffer, count, 0) < 0 ||
                 transfer(job->rx, buffer, count, 1) < 0;
        size -= (int64_t)count;
    }
    if (file >= 0)
        close(file);
    return failed ? job : NULL;
}

static void close_client(struct client *client)
{
    close(client->tx);
    close(client->rx);
    *client = (struct client){.tx = -1, .rx = -1};
}

static void register_client(struct client clients[], char message[])
{
    char tx[MESSAGE], rx[MESSAGE], extra;
    if (sscanf(message, "REGISTER %255s %255s %c", tx, rx, &extra) != 2)
        return;

    int keeper = open_fifo(rx, O_RDWR);
    if (keeper < 0)
        return;

    int slot = 0;
    while (slot < CLIENTS && clients[slot].tx >= 0)
        ++slot;
    int setup = slot < CLIENTS ? open_fifo(tx, O_RDWR) : -1;
    int in = setup >= 0 ? open_fifo(tx, O_RDONLY) : -1;
    int out = in >= 0 ? open_fifo(rx, O_WRONLY) : -1;
    if (setup >= 0)
        close(setup);
    /* После открытия FIFO сохраняем только нужные направления: EOF и EPIPE
       теперь зависят от клиента, а не от дескрипторов самого сервера. */
    if (in < 0 || in >= FD_SETSIZE || out < 0 || write(out, "ACK", 4) != 4) {
        if (in >= 0)
            close(in);
        if (out >= 0)
            close(out);
        (void)write(keeper, "ERR", 4);
    } else {
        clients[slot] = (struct client){.tx = in, .rx = out};
    }
    close(keeper);
}

static pid_t start_worker(struct client clients[], int slot, int directory,
                          int control, const char *name)
{
    sigset_t signals, old;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, &old) < 0)
        return -1;

    pid_t worker = fork();
    if (worker == 0) {
        /* Сервер однопоточный в момент fork. Потомок переживает его завершение. */
        if (setsid() < 0 || signal(SIGINT, SIG_IGN) == SIG_ERR ||
            signal(SIGTERM, SIG_DFL) == SIG_ERR ||
            sigprocmask(SIG_SETMASK, &old, NULL) < 0)
            _exit(1);

        struct job job = {.rx = clients[slot].rx, .directory = directory};
        strcpy(job.name, name);
        close(control);
        for (int i = 0; i < CLIENTS; ++i) {
            if (clients[i].tx >= 0)
                close(clients[i].tx);
            if (i != slot && clients[i].rx >= 0)
                close(clients[i].rx);
        }
        pthread_t thread;
        void *failed;
        if (pthread_create(&thread, NULL, send_file, &job) != 0 ||
            pthread_join(thread, &failed) != 0)
            _exit(1);
        _exit(failed != NULL);
    }
    sigprocmask(SIG_SETMASK, &old, NULL);
    return worker;
}

static void handle_client(struct client clients[], int slot, int directory, int control)
{
    struct client *client = &clients[slot];
    char message[MESSAGE];
    ssize_t count = read(client->tx, message, sizeof(message));
    if (count < 0 && (errno == EAGAIN || errno == EINTR))
        return;
    if (count != sizeof(message)) {
        close_client(client);
        return;
    }
    message[MESSAGE - 1] = '\0';
    if (!strcmp(message, "QUIT")) {
        close_client(client);
        return;
    }

    if (!strncmp(message, "GET ", 4)) {
        pid_t worker = start_worker(clients, slot, directory, control, message + 4);
        if (worker > 0) {
            client->worker = worker;
            return;
        }
    }
    int64_t error = -1;
    if (write(client->rx, &error, sizeof(error)) != sizeof(error))
        close_client(client);
}

static void reap_workers(struct client clients[])
{
    int status;
    pid_t child;
    while ((child = waitpid(-1, &status, WNOHANG)) > 0) {
        for (int i = 0; i < CLIENTS; ++i) {
            if (clients[i].worker == child) {
                if (!WIFEXITED(status) || WEXITSTATUS(status))
                    close_client(&clients[i]);
                else
                    clients[i].worker = 0;
                break;
            }
        }
    }
}

static int serve(const char *control_path, const char *root)
{
    int directory = open(root, O_RDONLY | O_DIRECTORY);
    if (directory < 0)
        return 1;
    if (mkfifo(control_path, 0600) < 0) {
        close(directory);
        return 1;
    }
    int control = open_fifo(control_path, O_RDWR);
    struct client clients[CLIENTS];
    for (int i = 0; i < CLIENTS; ++i)
        clients[i] = (struct client){.tx = -1, .rx = -1};
    if (control < 0 || control >= FD_SETSIZE)
        goto cleanup;

    puts("Server ready");
    fflush(stdout);
    while (!stopped) {
        reap_workers(clients);
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(control, &read_set);
        int highest = control;
        for (int i = 0; i < CLIENTS; ++i) {
            int fd = clients[i].tx;
            if (fd >= 0 && !clients[i].worker) {
                FD_SET(fd, &read_set);
                if (fd > highest)
                    highest = fd;
            }
        }
        /* Тайм-аут позволяет собрать завершившихся потомков даже без новых команд. */
        struct timeval timeout = {.tv_sec = 1};
        if (select(highest + 1, &read_set, NULL, NULL, &timeout) < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        for (int i = 0; i < CLIENTS; ++i)
            if (clients[i].tx >= 0 && !clients[i].worker && FD_ISSET(clients[i].tx, &read_set))
                handle_client(clients, i, directory, control);
        if (FD_ISSET(control, &read_set)) {
            char message[MESSAGE];
            if (read(control, message, sizeof(message)) == sizeof(message)) {
                message[MESSAGE - 1] = '\0';
                register_client(clients, message);
            }
        }
    }
cleanup:
    for (int i = 0; i < CLIENTS; ++i)
        if (clients[i].tx >= 0)
            close_client(&clients[i]);
    if (control >= 0)
        close(control);
    close(directory);
    unlink(control_path);
    return stopped ? 0 : 1;
}

static int download(const char *control_path, const char *name, const char *path)
{
    if (!valid_name(name) || strlen(name) >= MESSAGE - 4)
        return 1;
    char folder[] = "/tmp/fifo-files.XXXXXX";
    if (!mkdtemp(folder))
        return 1;
    char tx[64], rx[64], message[MESSAGE] = {0}, ack[4];
    snprintf(tx, sizeof(tx), "%s/tx", folder);
    snprintf(rx, sizeof(rx), "%s/rx", folder);
    int in = -1, out = -1, control = -1, file = -1, registered = 0, result = 1;
    if (mkfifo(tx, 0600) < 0 || mkfifo(rx, 0600) < 0 ||
        (in = open_fifo(rx, O_RDWR)) < 0 ||
        (out = open_fifo(tx, O_RDWR)) < 0 ||
        (control = open_fifo(control_path, O_WRONLY)) < 0)
        goto cleanup;

    snprintf(message, sizeof(message), "REGISTER %s %s", tx, rx);
    if (transfer(control, message, sizeof(message), 1) < 0 ||
        transfer(in, ack, sizeof(ack), 0) < 0 || memcmp(ack, "ACK", 4))
        goto cleanup;

    registered = 1;
    file = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (file < 0)
        goto cleanup;
    snprintf(message, sizeof(message), "GET %s", name);
    int64_t size;
    if (transfer(out, message, sizeof(message), 1) < 0 ||
        transfer(in, &size, sizeof(size), 0) < 0 || size < 0)
        goto cleanup;
    char buffer[8192];
    while (size > 0) {
        size_t count = size < (int64_t)sizeof(buffer) ? (size_t)size : sizeof(buffer);
        if (transfer(in, buffer, count, 0) < 0 || transfer(file, buffer, count, 1) < 0)
            break;
        size -= (int64_t)count;
    }
    if (size == 0)
        result = 0;

cleanup:
    if (file >= 0) {
        if (close(file) < 0)
            result = 1;
        if (result)
            unlink(path);
    }
    if (registered) {
        strcpy(message, "QUIT");
        (void)write(out, message, sizeof(message));
    }
    if (out >= 0) close(out);
    if (in >= 0) close(in);
    if (control >= 0) close(control);
    unlink(tx);
    unlink(rx);
    rmdir(folder);
    return result;
}

int main(int argc, char **argv)
{
    struct sigaction action = {.sa_handler = stop};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0 ||
        signal(SIGPIPE, SIG_IGN) == SIG_ERR)
        return 1;

    if (argc == 4 && !strcmp(argv[1], "server")) {
        if (!serve(argv[2], argv[3]))
            return 0;
        fputs("Server failed\n", stderr);
    } else if (argc == 5 && !strcmp(argv[1], "client")) {
        if (!download(argv[2], argv[3], argv[4]))
            return 0;
        fputs("Download failed: check server, filename and output path\n", stderr);
    } else {
        fprintf(stderr, "Usage: %s server FIFO DIRECTORY | client FIFO FILE OUTPUT\n", argv[0]);
    }
    return 1;
}
