#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <signal.h>

static int request(int tx, int rx, const char *name, const char *output)
{
    char msg[MESSAGE] = {0};
    if (strlen(name) > 255 || strpbrk(name, " \t\n")) return -1;
    snprintf(msg, sizeof(msg), "GET %s", name);
    if (write_all(tx, msg, sizeof(msg)) < 0) return -1;
    int64_t size;
    if (read_all(rx, &size, sizeof(size)) < 0 || size < 0) {
        fprintf(stderr, "File unavailable\n");
        return -1;
    }
    int fd = open(output, O_WRONLY | O_CREAT | O_EXCL, 0600);
    int result = fd < 0 ? -1 : 0;
    if (fd < 0) perror(output);
    char buf[4096];
    while (size > 0) {
        size_t n = size < (int64_t)sizeof(buf) ? (size_t)size : sizeof(buf);
        if (read_all(rx, buf, n) < 0) { result = -1; break; }
        if (fd >= 0 && result == 0 && write_all(fd, buf, n) < 0) result = -1;
        size -= n;
    }
    if (fd >= 0) {
        if (close(fd) < 0) result = -1;
        if (result) unlink(output);
    }
    return result;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s filename output\n", argv[0]);
        return 1;
    }
    char dir[] = "/tmp/task7_client_XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    char tx_path[128], rx_path[128];
    snprintf(tx_path, sizeof(tx_path), "%s/tx", dir);
    snprintf(rx_path, sizeof(rx_path), "%s/rx", dir);
    int tx = -1, rx = -1, control = -1, result = 1;
    if (mkfifo(tx_path, 0600) < 0 || mkfifo(rx_path, 0600) < 0) goto done;
    tx = open(tx_path, O_RDWR);
    rx = open(rx_path, O_RDWR);
    control = open(CONTROL, O_WRONLY | O_NONBLOCK);
    if (tx < 0 || rx < 0 || control < 0) { perror("open"); goto done; }
    char msg[MESSAGE] = {0};
    snprintf(msg, sizeof(msg), "REGISTER %s %s", tx_path, rx_path);
    /* A single write of PIPE_BUF bytes or less is atomic on a FIFO. */
    ssize_t n;
    do { n = write(control, msg, sizeof(msg)); } while (n < 0 && errno == EINTR);
    if (n != sizeof(msg)) { perror("register"); goto done; }
    char ack[3];
    if (read_all(rx, ack, sizeof(ack)) < 0 || memcmp(ack, "ACK", 3)) goto done;
    result = request(tx, rx, argv[1], argv[2]) != 0;
    memset(msg, 0, sizeof(msg));
    strcpy(msg, "QUIT");
    write_all(tx, msg, sizeof(msg));
done:
    if (control >= 0) close(control);
    if (tx >= 0) close(tx);
    if (rx >= 0) close(rx);
    unlink(tx_path); unlink(rx_path); rmdir(dir);
    return result;
}
