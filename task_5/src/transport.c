#define _POSIX_C_SOURCE 200809L

#include "transport.h"

#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>

#define DATA_SIGNAL (SIGRTMIN)
#define ACK_SIGNAL (SIGRTMIN + 1)
#define ACK_TIMEOUT_SECONDS 2U

typedef union {
    int raw;
    unsigned char bytes[sizeof(int)];
} SignalPacket;

typedef struct {
    char buffer[MAX_MESSAGE];
    size_t length;
} ReceiverState;

static volatile sig_atomic_t partner_pid = 0;
static volatile sig_atomic_t ack_received = 0;
static volatile sig_atomic_t timeout_reached = 0;

static ReceiverState receiver_state;

static int WriteAll(int fd, const char *buffer, size_t length)
{
    size_t total_written = 0;

    while (total_written < length) {
        ssize_t bytes_written = write(fd, buffer + total_written, length - total_written);
        if (bytes_written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (bytes_written == 0) {
            return -1;
        }
        total_written += (size_t)bytes_written;
    }

    return 0;
}

static void PrintMessage(const char *text, size_t length)
{
    static const char connected_notice[] = "\r[partner connected]\n> ";
    static const char partner_prefix[] = "\r[partner] ";
    static const char prompt_suffix[] = "\n> ";

    if (length == 0) {
        if (WriteAll(STDOUT_FILENO, connected_notice, sizeof(connected_notice) - 1) < 0) {
            return;
        }
        return;
    }

    if (WriteAll(STDOUT_FILENO, partner_prefix, sizeof(partner_prefix) - 1) < 0) {
        return;
    }
    if (WriteAll(STDOUT_FILENO, text, length) < 0) {
        return;
    }
    if (WriteAll(STDOUT_FILENO, prompt_suffix, sizeof(prompt_suffix) - 1) < 0) {
        return;
    }
}

static void OnData(int signal_number, siginfo_t *info, void *context)
{
    (void)signal_number;
    (void)context;

    int saved_errno = errno;

    if (info == NULL) {
        errno = saved_errno;
        return;
    }

    if (partner_pid == 0) {
        partner_pid = info->si_pid;
    } else if (info->si_pid != partner_pid) {
        errno = saved_errno;
        return;
    }

    SignalPacket packet;
    packet.raw = info->si_value.sival_int;

    for (size_t byte_index = 0; byte_index < sizeof(packet.bytes); ++byte_index) {
        unsigned char current_byte = packet.bytes[byte_index];
        if (current_byte == '\0') {
            PrintMessage(receiver_state.buffer, receiver_state.length);
            receiver_state.length = 0;
            break;
        }

        if (receiver_state.length < MAX_MESSAGE) {
            receiver_state.buffer[receiver_state.length] = (char)current_byte;
            receiver_state.length++;
        }
    }

    if (kill(partner_pid, ACK_SIGNAL) < 0) {
        errno = saved_errno;
        return;
    }

    errno = saved_errno;
}

static void OnAck(int signal_number)
{
    (void)signal_number;
    ack_received = 1;
}

static void OnAlarm(int signal_number)
{
    (void)signal_number;
    timeout_reached = 1;
}

int SetupSignals(void)
{
    if (ACK_SIGNAL > SIGRTMAX) {
        return -1;
    }

    struct sigaction data_action;
    memset(&data_action, 0, sizeof(data_action));
    data_action.sa_sigaction = OnData;
    data_action.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&data_action.sa_mask);
    sigaddset(&data_action.sa_mask, DATA_SIGNAL);
    if (sigaction(DATA_SIGNAL, &data_action, NULL) < 0) {
        return -1;
    }

    struct sigaction ack_action;
    memset(&ack_action, 0, sizeof(ack_action));
    ack_action.sa_handler = OnAck;
    ack_action.sa_flags = SA_RESTART;
    sigemptyset(&ack_action.sa_mask);
    if (sigaction(ACK_SIGNAL, &ack_action, NULL) < 0) {
        return -1;
    }

    struct sigaction alarm_action;
    memset(&alarm_action, 0, sizeof(alarm_action));
    alarm_action.sa_handler = OnAlarm;
    sigemptyset(&alarm_action.sa_mask);
    if (sigaction(SIGALRM, &alarm_action, NULL) < 0) {
        return -1;
    }

    sigset_t blocked_signals;
    sigemptyset(&blocked_signals);
    sigaddset(&blocked_signals, ACK_SIGNAL);
    sigaddset(&blocked_signals, SIGALRM);
    if (sigprocmask(SIG_BLOCK, &blocked_signals, NULL) < 0) {
        return -1;
    }

    return 0;
}

pid_t GetPartner(void)
{
    return (pid_t)partner_pid;
}

void SetPartner(pid_t pid)
{
    partner_pid = (sig_atomic_t)pid;
}

static int SendPacket(int raw_payload)
{
    if (partner_pid <= 0) {
        return -1;
    }

    sigset_t wait_mask;
    if (sigprocmask(SIG_BLOCK, NULL, &wait_mask) < 0) {
        return -1;
    }
    sigdelset(&wait_mask, ACK_SIGNAL);
    sigdelset(&wait_mask, SIGALRM);

    union sigval signal_value;
    signal_value.sival_int = raw_payload;

    ack_received = 0;
    if (sigqueue((pid_t)partner_pid, DATA_SIGNAL, signal_value) < 0) {
        return -1;
    }

    while (ack_received == 0) {
        timeout_reached = 0;
        alarm(ACK_TIMEOUT_SECONDS);
        sigsuspend(&wait_mask);
        alarm(0);

        if (timeout_reached != 0) {
            if (kill((pid_t)partner_pid, 0) < 0) {
                return -1;
            }
        }
    }

    return 0;
}

int SendMessage(const char *text)
{
    if (text == NULL) {
        return -1;
    }

    const size_t chunk_size = sizeof(int);
    size_t text_length = strlen(text);

    for (size_t offset = 0; offset <= text_length; offset += chunk_size) {
        SignalPacket packet;
        memset(&packet, 0, sizeof(packet));

        for (size_t byte_index = 0; byte_index < chunk_size; ++byte_index) {
            size_t char_index = offset + byte_index;
            if (char_index < text_length) {
                packet.bytes[byte_index] = (unsigned char)text[char_index];
            } else {
                packet.bytes[byte_index] = '\0';
                break;
            }
        }

        if (SendPacket(packet.raw) < 0) {
            return -1;
        }
    }

    return 0;
}