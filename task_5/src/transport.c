#include "transport.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define BIT_ZERO SIGUSR1
#define BIT_ONE SIGUSR2
#ifdef SIGRTMIN
#define ACK_SIGNAL SIGRTMIN
#else
#define ACK_SIGNAL SIGURG
#endif

static volatile sig_atomic_t partner = 0;
static volatile sig_atomic_t ack_received = 0;
static volatile sig_atomic_t timeout = 0;

static unsigned char current_byte = 0;
static int bits_count = 0;
static char message[MAX_MESSAGE];
static int message_len = 0;

static void WriteString(const char* s)
{
    ssize_t r = write(STDOUT_FILENO, s, strlen(s));
    (void)r;
}

static void PrintMessage(void)
{
    if (message_len == 0) {
        WriteString("\r[partner connected]\n> ");
        return;
    }
    WriteString("\r[partner] ");
    ssize_t r = write(STDOUT_FILENO, message, message_len);
    (void)r;
    WriteString("\n> ");
}

static void OnBit(int sig, siginfo_t* info, void* context)
{
    (void)context;
    int saved_errno = errno;

    if (partner == 0)
        partner = info->si_pid;

    current_byte = (current_byte << 1) | (sig == BIT_ONE);
    bits_count++;

    if (bits_count == 8) {
        if (current_byte == '\0') {
            PrintMessage();
            message_len = 0;
        } else if (message_len < MAX_MESSAGE) {
            message[message_len++] = current_byte;
        }
        current_byte = 0;
        bits_count = 0;
    }

    kill(partner, ACK_SIGNAL);
    errno = saved_errno;
}

static void OnAck(int sig)
{
    (void)sig;
    ack_received = 1;
}

static void OnAlarm(int sig)
{
    (void)sig;
    timeout = 1;
}

void SetupSignals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = OnBit;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaddset(&sa.sa_mask, BIT_ZERO);
    sigaddset(&sa.sa_mask, BIT_ONE);
    sigaction(BIT_ZERO, &sa, NULL);
    sigaction(BIT_ONE, &sa, NULL);

    sa.sa_handler = OnAck;
    sa.sa_flags = SA_RESTART;
    sigaction(ACK_SIGNAL, &sa, NULL);

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = OnAlarm;
    sigaction(SIGALRM, &sa, NULL);

    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked, ACK_SIGNAL);
    sigaddset(&blocked, SIGALRM);
    sigprocmask(SIG_BLOCK, &blocked, NULL);
}

pid_t GetPartner(void)
{
    return partner;
}

void SetPartner(pid_t pid)
{
    partner = pid;
}

static int SendBit(int bit)
{
    sigset_t wait_mask;
    sigprocmask(SIG_BLOCK, NULL, &wait_mask);
    sigdelset(&wait_mask, ACK_SIGNAL);
    sigdelset(&wait_mask, SIGALRM);

    ack_received = 0;
    if (kill(partner, bit ? BIT_ONE : BIT_ZERO) < 0)
        return -1;

    while (!ack_received) {
        timeout = 0;
        alarm(2);
        sigsuspend(&wait_mask);
        alarm(0);
        if (timeout && kill(partner, 0) < 0)
            return -1;
    }
    return 0;
}

int SendMessage(const char* text)
{
    size_t len = strlen(text);
    for (size_t i = 0; i <= len; i++) {
        unsigned char byte = text[i];
        for (int b = 7; b >= 0; b--) {
            if (SendBit((byte >> b) & 1) < 0)
                return -1;
        }
    }
    return 0;
}
