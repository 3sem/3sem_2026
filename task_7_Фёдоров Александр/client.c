#include "common.h"

static char folder[] = "/tmp/hw7-client-XXXXXX", txpath[200], rxpath[200];
static const char *output;
static int tx = -1, rx = -1, out = -1, complete;

static void cleanup(void)
{
    if (tx >= 0) {
        if (write(tx, "QUIT\n", 5) < 0) perror("QUIT");
        close(tx);
    }
    if (rx >= 0) close(rx);
    if (out >= 0) { close(out); if (!complete) unlink(output); }
    if (*txpath) unlink(txpath);
    if (*rxpath) unlink(rxpath);
    rmdir(folder);
}

static void interrupted(int sig) { (void)sig; }

int main(int argc, char **argv)
{
    if (argc != 4 || !filename_ok(argv[2])) {
        fprintf(stderr, "Usage: %s command_fifo filename new_output\n", argv[0]); return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa = {.sa_handler = interrupted};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
    if (!mkdtemp(folder)) fail("mkdtemp");
    atexit(cleanup);
    output = argv[3];
    out = open(output, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (out < 0) fail("new output");
    snprintf(txpath, sizeof(txpath), "%s/tx", folder);
    snprintf(rxpath, sizeof(rxpath), "%s/rx", folder);
    if (mkfifo(txpath, 0600) || mkfifo(rxpath, 0600)) fail("mkfifo");
    tx = fifo_open(txpath); rx = fifo_open(rxpath);
    if (tx < 0 || rx < 0) fail("open FIFO");
    int command = open(argv[1], O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (command < 0) fail("server FIFO");
    struct stat st;
    if (fstat(command, &st) || !S_ISFIFO(st.st_mode)) { close(command); errno = EINVAL; fail("server FIFO"); }
    char line[LINE];
    int len = snprintf(line, sizeof(line), "REGISTER %s %s\n", txpath, rxpath);
    /* Одна запись короче PIPE_BUF: регистрации разных клиентов не смешиваются. */
    if (wait_fd(command, POLLOUT) || write(command, line, (size_t)len) != len) { close(command); fail("REGISTER"); }
    close(command);
    if (read_line(rx, line)) fail("ACK");
    if (strcmp(line, "ACK")) { fprintf(stderr, "%s\n", line); return 1; }
    snprintf(line, sizeof(line), "GET %s\n", argv[2]);
    if (send_all(tx, line, strlen(line)) || read_line(rx, line)) fail("GET");
    uintmax_t left; char extra;
    if (sscanf(line, "OK %ju%c", &left, &extra) != 1) { fprintf(stderr, "%s\n", line); return 1; }
    char buf[65536];
    while (left) {
        size_t size = left < sizeof(buf) ? (size_t)left : sizeof(buf);
        ssize_t n = receive(rx, buf, size);
        if (n <= 0) { if (!n) errno = EPIPE; fail("file truncated"); }
        if (send_all(out, buf, (size_t)n)) fail("output write");
        left -= (size_t)n;
    }
    if (close(out)) { out = -1; unlink(output); fail("output close"); }
    out = -1; complete = 1;
    printf("Saved %s\n", output);
    return 0;
}
