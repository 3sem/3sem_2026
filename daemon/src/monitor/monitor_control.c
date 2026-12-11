#define _GNU_SOURCE

#include "monitor/monitor_control.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char control_name[] = "control.fifo";
static const char reply_name[] = "reply.fifo";
static const char reply_prefix[] = ".reply-";

static bool ignore_broken_pipe(void) {
    struct sigaction action = {.sa_handler = SIG_IGN};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGPIPE, &action, NULL) == -1) {
        perror("Could not ignore SIGPIPE");
        return false;
    }
    return true;
}

bool open_monitor_control(struct monitor_control* control,
                          const char* history_directory) {
    if (!ignore_broken_pipe())
        return false;

    int directory_fd = open(history_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory_fd == -1) {
        perror(history_directory);
        return false;
    }
    const char temporary_name[] = ".control.fifo.tmp";
    if (mkfifoat(directory_fd, temporary_name, 0600) == -1) {
        perror(temporary_name);
        close(directory_fd);
        return false;
    }

    /* A Linux FIFO opened read/write stays ready for clients between requests. */
    int fifo_fd = openat(directory_fd, temporary_name, O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fifo_fd == -1 || renameat2(directory_fd, temporary_name, directory_fd, control_name, RENAME_NOREPLACE) == -1) {
        perror(control_name);
        if (fifo_fd != -1)
            close(fifo_fd);
        unlinkat(directory_fd, temporary_name, 0);
        close(directory_fd);
        return false;
    }

    *control = (struct monitor_control){.directory_fd = directory_fd, .fifo_fd = fifo_fd};
    return true;
}

bool close_monitor_control(struct monitor_control* control) {
    bool success = true;
    if (unlinkat(control->directory_fd, control_name, 0) == -1) {
        perror(control_name);
        success = false;
    }
    if (close(control->fifo_fd) == -1) {
        perror(control_name);
        success = false;
    }
    if (close(control->directory_fd) == -1) {
        perror("Could not close the monitor control directory");
        success = false;
    }
    return success;
}

static bool wait_for_io(int fd,
                        short events,
                        int timeout_ms) {
    struct pollfd descriptor = {.fd = fd, .events = events};
    int ready;
    do {
        ready = poll(&descriptor, 1, timeout_ms);
    } while (ready == -1 && errno == EINTR);

    if (ready > 0)
        return true;
    if (ready == 0)
        errno = ETIMEDOUT;
    return false;
}

static bool write_bytes(int fd,
                        const char* data,
                        size_t length,
                        int timeout_ms) {
    while (length > 0) {
        ssize_t written = write(fd, data, length);
        if (written > 0) {
            data += written;
            length -= (size_t)written;
            continue;
        }
        if (written == -1 && errno == EINTR)
            continue;
        if (written == -1 && (errno == EAGAIN || errno == EWOULDBLOCK) && wait_for_io(fd, POLLOUT, timeout_ms))
            continue;
        if (written == 0)
            errno = EIO;
        return false;
    }
    return true;
}

static bool valid_reply_directory(const char* name) {
    const size_t prefix_length = sizeof(reply_prefix) - 1;
    return strlen(name) == prefix_length + 6 && strncmp(name, reply_prefix, prefix_length) == 0 &&
           strspn(name + prefix_length, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") == 6;
}

static int open_fifo_at(int directory_fd,
                        const char* name,
                        int flags) {
    int fd = openat(directory_fd, name, flags | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1)
        return -1;

    struct stat info;
    if (fstat(fd, &info) == -1) {
        int failure = errno;
        close(fd);
        errno = failure;
        return -1;
    }
    if (!S_ISFIFO(info.st_mode)) {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    return fd;
}

static bool parse_command(char* text,
                          struct monitor_command* command) {
    char* value = strchr(text, ' ');
    if (value != NULL)
        *value++ = '\0';

    if (strcmp(text, "period") == 0) {
        command->kind = MONITOR_COMMAND_PERIOD;
    } else if (strcmp(text, "pid") == 0) {
        command->kind = MONITOR_COMMAND_PID;
    } else if (strcmp(text, "diff") == 0) {
        command->kind = MONITOR_COMMAND_DIFF;
        if (value == NULL) {
            command->value = 1;
            return true;
        }
    } else {
        return false;
    }

    if (value == NULL || value[0] < '0' || value[0] > '9')
        return false;
    char* end;
    errno = 0;
    long number = strtol(value, &end, 10);
    if (*end != '\0' || errno == ERANGE || number <= 0 || number > INT_MAX)
        return false;

    command->value = number;
    return true;
}

static bool write_reply_header(int fd,
                               bool success,
                               uintmax_t length) {
    char header[32];
    int written = snprintf(header, sizeof(header), "%c%ju\n", success ? '0' : '1', length);
    return written > 0 && (size_t)written < sizeof(header) && write_bytes(fd, header, (size_t)written, 250);
}

static void send_reply_error(int fd,
                             const char* message) {
    size_t length = strlen(message);
    if (write_reply_header(fd, false, length))
        write_bytes(fd, message, length, 250);
}

static void send_reply(int fd,
                       FILE* reply,
                       bool success) {
    if (fflush(reply) == EOF) {
        send_reply_error(fd, "Could not prepare the monitor response\n");
        return;
    }
    off_t size = ftello(reply);
    if (size < 0 || fseeko(reply, 0, SEEK_SET) == -1) {
        send_reply_error(fd, "Could not prepare the monitor response\n");
        return;
    }
    if (!write_reply_header(fd, success, (uintmax_t)size))
        return;

    char buffer[4096];
    size_t length;
    while ((length = fread(buffer, 1, sizeof(buffer), reply)) > 0)
        if (!write_bytes(fd, buffer, length, 250))
            return;
}

static void handle_line(struct monitor_control* control,
                        bool (*handle)(const struct monitor_command* command,
                                       FILE* reply,
                                       void* context),
                        void* context) {
    char* text = strchr(control->line, ' ');
    if (text == NULL)
        return;
    *text++ = '\0';
    if (!valid_reply_directory(control->line))
        return;

    int reply_directory = openat(control->directory_fd, control->line, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (reply_directory == -1)
        return;
    int reply_fd = open_fifo_at(reply_directory, reply_name, O_WRONLY);
    close(reply_directory);
    if (reply_fd == -1)
        return;

    FILE* reply = tmpfile();
    if (reply == NULL) {
        send_reply_error(reply_fd, "Could not allocate a monitor response\n");
    } else {
        fcntl(fileno(reply), F_SETFD, FD_CLOEXEC);
        struct monitor_command command;
        bool success = false;
        if (parse_command(text, &command))
            success = handle(&command, reply, context);
        else
            fputs("Invalid command. Use period N, pid PID or diff [K].\n", reply);
        send_reply(reply_fd, reply, success);
        fclose(reply);
    }
    close(reply_fd);
}

bool read_monitor_control(struct monitor_control* control,
                          bool (*handle)(const struct monitor_command* command,
                                         FILE* reply,
                                         void* context),
                          void* context) {
    char bytes[512];
    ssize_t length;
    do {
        length = read(control->fifo_fd, bytes, sizeof(bytes));
    } while (length == -1 && errno == EINTR);
    if (length == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return true;
        perror(control_name);
        return false;
    }

    for (ssize_t index = 0; index < length; ++index) {
        char byte = bytes[index];
        if (byte == '\n') {
            if (!control->discard_line) {
                control->line[control->length] = '\0';
                handle_line(control, handle, context);
            }
            control->length = 0;
            control->discard_line = false;
        } else if (byte == '\0' || control->length == sizeof(control->line) - 1) {
            control->discard_line = true;
        } else if (!control->discard_line) {
            control->line[control->length++] = byte;
        }
    }
    return true;
}

static bool parse_reply_header(char* header,
                               uintmax_t* length) {
    if ((header[0] != '0' && header[0] != '1') || header[1] < '0' || header[1] > '9')
        return false;

    char* end;
    errno = 0;
    *length = strtoumax(header + 1, &end, 10);
    return *end == '\0' && errno != ERANGE;
}

static bool receive_reply(int reply_fd,
                          int* keep_open) {
    const int timeout_ms = 10000;
    FILE* output = NULL;
    bool success = false;
    char header[32];
    size_t header_length = 0;
    uintmax_t remaining = 0;
    char buffer[4096];

    while (true) {
        if (!wait_for_io(reply_fd, POLLIN, timeout_ms)) {
            perror("Could not receive the monitor response");
            return false;
        }
        ssize_t count = read(reply_fd, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            perror("Could not read the monitor response");
            return false;
        }
        if (count == 0)
            break;

        size_t start = 0;
        if (output == NULL) {
            const char* newline = memchr(buffer, '\n', (size_t)count);
            size_t fragment = newline == NULL ? (size_t)count : (size_t)(newline - buffer);
            if (fragment >= sizeof(header) - header_length || memchr(buffer, '\0', fragment) != NULL) {
                fprintf(stderr, "Invalid header in the monitor response\n");
                return false;
            }
            memcpy(header + header_length, buffer, fragment);
            header_length += fragment;
            if (newline == NULL)
                continue;

            header[header_length] = '\0';
            if (header_length < 2 || !parse_reply_header(header, &remaining)) {
                fprintf(stderr, "Invalid header in the monitor response\n");
                return false;
            }
            success = header[0] == '0';
            output = success ? stdout : stderr;
            start = fragment + 1;
            close(*keep_open);
            *keep_open = -1;
        }
        size_t length = (size_t)count - start;
        if ((uintmax_t)length > remaining) {
            fprintf(stderr, "Unexpected data in the monitor response\n");
            return false;
        }
        if (fwrite(buffer + start, 1, length, output) != length) {
            perror("Could not write the monitor response");
            return false;
        }
        remaining -= length;
    }

    if (output == NULL || remaining != 0 || fflush(output) == EOF) {
        fprintf(stderr, "Could not finish the monitor response\n");
        return false;
    }
    return success;
}

bool send_monitor_command(const char* history_directory,
                          int argument_count,
                          char* const arguments[]) {
    if (argument_count < 1 || argument_count > 2 || strpbrk(arguments[0], " \t\r\n") != NULL ||
        (argument_count == 2 && strpbrk(arguments[1], " \t\r\n") != NULL)) {
        fprintf(stderr, "Use period N, pid PID or diff [K]\n");
        return false;
    }
    if (!ignore_broken_pipe())
        return false;

    int directory_fd = open(history_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory_fd == -1) {
        perror(history_directory);
        return false;
    }

    bool success = false;
    int control_fd = -1;
    int reply_directory_fd = -1;
    int reply_fd = -1;
    int keep_open = -1;
    const char* reply_directory = NULL;
    char path[64];

    control_fd = open_fifo_at(directory_fd, control_name, O_WRONLY);
    if (control_fd == -1) {
        perror(control_name);
        goto done;
    }
    int length = snprintf(path, sizeof(path), "/proc/self/fd/%d/%sXXXXXX", directory_fd, reply_prefix);
    if (length < 0 || (size_t)length >= sizeof(path)) {
        fprintf(stderr, "Could not format the monitor response directory path\n");
        goto done;
    }
    if (mkdtemp(path) == NULL) {
        perror(path);
        goto done;
    }

    reply_directory = strrchr(path, '/') + 1;
    reply_directory_fd = openat(directory_fd, reply_directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (reply_directory_fd == -1 || mkfifoat(reply_directory_fd, reply_name, 0600) == -1) {
        perror(reply_name);
        goto done;
    }
    reply_fd = open_fifo_at(reply_directory_fd, reply_name, O_RDONLY);
    if (reply_fd != -1)
        keep_open = open_fifo_at(reply_directory_fd, reply_name, O_WRONLY);
    if (reply_fd == -1 || keep_open == -1) {
        perror(reply_name);
        goto done;
    }

    char request[128];
    length = argument_count == 1 ? snprintf(request, sizeof(request), "%s %s\n", reply_directory, arguments[0])
                                 : snprintf(request, sizeof(request), "%s %s %s\n", reply_directory, arguments[0], arguments[1]);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        fprintf(stderr, "The monitor command is too long\n");
        goto done;
    }
    if (!write_bytes(control_fd, request, (size_t)length, 1000)) {
        perror(control_name);
        goto done;
    }
    close(control_fd);
    control_fd = -1;
    success = receive_reply(reply_fd, &keep_open);

done:
    if (keep_open != -1)
        close(keep_open);
    if (reply_fd != -1)
        close(reply_fd);
    if (reply_directory_fd != -1) {
        unlinkat(reply_directory_fd, reply_name, 0);
        close(reply_directory_fd);
    }
    if (reply_directory != NULL)
        unlinkat(directory_fd, reply_directory, AT_REMOVEDIR);
    if (control_fd != -1)
        close(control_fd);
    close(directory_fd);
    return success;
}
