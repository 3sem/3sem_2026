#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { ZERO = SIGUSR1, ONE = SIGUSR2, TIMEOUT_SECONDS = 10 };

static sigset_t wait_mask;
static volatile sig_atomic_t peer_pid;
static volatile sig_atomic_t received_signal;
static volatile sig_atomic_t interrupted;

static void handleSignal(int signum, siginfo_t *info, void *context)
{
    (void)context;
    if (signum == SIGALRM || signum == SIGINT || signum == SIGTERM) {
        interrupted = signum;
    } else {
        if (peer_pid == 0)
            peer_pid = info->si_pid;
        // На macOS у очередного сигнала si_pid иногда равен 0.
        if (peer_pid > 0 && (info->si_pid == 0 || info->si_pid == peer_pid))
            received_signal = signum;
    }
}

static int prepareSignals(void)
{
    const int signals[] = {ZERO, ONE, SIGALRM, SIGINT, SIGTERM};
    struct sigaction action = {.sa_sigaction = handleSignal, .sa_flags = SA_SIGINFO};
    sigemptyset(&action.sa_mask);
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); ++i)
        sigaddset(&action.sa_mask, signals[i]);

    if (sigprocmask(SIG_BLOCK, &action.sa_mask, &wait_mask) == -1)
        return -1;
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); ++i) {
        if (sigaction(signals[i], &action, NULL) == -1)
            return -1;
        sigdelset(&wait_mask, signals[i]);
    }
    return 0;
}

static int waitSignal(void)
{
    // Сигналы заблокированы до sigsuspend, поэтому ранний ответ не потеряется.
    received_signal = 0;
    if (peer_pid != 0)
        alarm(TIMEOUT_SECONDS);
    while (!received_signal && !interrupted)
        sigsuspend(&wait_mask);
    alarm(0);
    if (interrupted) {
        errno = interrupted == SIGALRM ? ETIMEDOUT : EINTR;
        return -1;
    }
    return received_signal;
}

static int sendBit(int bit)
{
    if (kill(peer_pid, bit ? ONE : ZERO) == -1)
        return -1;
    int reply = waitSignal();
    if (reply == ZERO)
        return 0;
    if (reply == ONE)
        errno = EIO;  // Приёмник сообщил об ошибке записи.
    return -1;
}

static int sendBytes(FILE *input)
{
    int byte;
    while ((byte = fgetc(input)) != EOF) {
        if (sendBit(1) == -1)  // Впереди ещё один байт.
            return -1;
        for (int shift = 7; shift >= 0; --shift) {
            if (sendBit((byte >> shift) & 1) == -1)
                return -1;
        }
    }
    return ferror(input) ? -1 : sendBit(0);  // Конец файла.
}

static int sendFile(const char *path)
{
    FILE *input = fopen(path, "rb");
    if (!input)
        return -1;
    int result = sendBytes(input);
    int saved_errno = errno;
    fclose(input);
    errno = saved_errno;
    return result;
}

static int receiveBytes(FILE *output)
{
    for (;;) {
        int marker = waitSignal();
        if (marker == -1)
            return -1;
        if (marker == ZERO)
            return 0;
        if (kill(peer_pid, ZERO) == -1)
            return -1;
        unsigned int byte = 0;
        for (int i = 0; i < 8; ++i) {
            int bit = waitSignal();
            if (bit == -1)
                return -1;
            byte = (byte << 1) | (bit == ONE);
            if (i == 7 && fputc((int)byte, output) == EOF)
                return -1;
            if (kill(peer_pid, ZERO) == -1)
                return -1;
        }
    }
}

static int receiveFile(const char *path)
{
    const char suffix[] = ".XXXXXX";
    char *temp_path = malloc(strlen(path) + sizeof(suffix));
    if (!temp_path)
        return -1;
    sprintf(temp_path, "%s%s", path, suffix);
    int fd = mkstemp(temp_path);
    if (fd == -1) {
        free(temp_path);
        return -1;
    }
    FILE *output = fdopen(fd, "wb");
    int result = -1;
    if (output) {
        printf("PID приёмника: %ld\n", (long)getpid());
        fflush(stdout);
        result = receiveBytes(output);
        if (fclose(output) == EOF)
            result = -1;
        if (result == 0)
            result = rename(temp_path, path);
    } else {
        close(fd);
    }
    if (result == -1) {
        int saved_errno = errno;
        unlink(temp_path);
        if (peer_pid != 0)
            kill(peer_pid, ONE);
        errno = saved_errno;
    } else {
        result = kill(peer_pid, ZERO);  // Подтверждаем сохранение файла.
    }
    free(temp_path);
    return result;
}

int main(int argc, char **argv)
{
    int sending = argc == 4 && strcmp(argv[1], "send") == 0;
    int receiving = argc == 3 && strcmp(argv[1], "receive") == 0;
    if (!sending && !receiving) {
        fprintf(stderr, "Приём: %s receive ФАЙЛ_КОПИИ\n"
                        "Отправка: %s send PID ИСХОДНЫЙ_ФАЙЛ\n", argv[0], argv[0]);
        return 1;
    }
    if (sending) {
        char *end;
        errno = 0;
        long pid = strtol(argv[2], &end, 10);
        if (errno || *end || pid <= 0 || pid > INT_MAX || pid == getpid()) {
            fprintf(stderr, "Укажите PID приёмника.\n");
            return 1;
        }
        peer_pid = (pid_t)pid;
    }
    if (prepareSignals() == -1) {
        perror("Настройка сигналов");
        return 1;
    }
    if ((sending ? sendFile(argv[3]) : receiveFile(argv[2])) == -1) {
        perror(sending ? "Отправка" : "Приём");
        return 1;
    }
    puts(sending ? "Копия сохранена приёмником." : "Файл сохранён.");
    return 0;
}
