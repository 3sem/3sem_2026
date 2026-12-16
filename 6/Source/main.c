#include <stdio.h>
#include <unistd.h>
#include <poll.h>
#include <sys/inotify.h>

#include <sys/timerfd.h>
#include <stdint.h>
#include <fcntl.h>

#include <sys/stat.h>
#include <sys/signalfd.h>


#include "monitor.h"
#include "sys_v_queue.h"
#include "commands.h"
#include "signals.h"
#include "cmd_args.h"

#define IN_EVENT_DATA_LEN (sizeof(struct inotify_event))
#define INOTIFY_BUFFER_SIZE 8192

enum {
    FD_POLL_SIGNAL  = 0,
    FD_POLL_INOTIFY = 1,
    FD_POLL_TIMER   = 2,
    FD_POLL_MAX     = 3,
};

static int setup_timer(int period_ms) {
    int tfd = timerfd_create(CLOCK_MONOTONIC, 0);
    if (tfd < 0) {
        perror("timerfd_create");
        return -1;
    }

    struct itimerspec ts = {0};
    ts.it_interval.tv_sec  = period_ms / 1000;
    ts.it_interval.tv_nsec = (period_ms % 1000) * 1000000L;
    ts.it_value            = ts.it_interval;

    if (timerfd_settime(tfd, 0, &ts, NULL) < 0) {
        perror("timerfd_settime");
        close(tfd);
        return -1;
    }
    return tfd;
}

static int daemonize();
static void check_changes(monitors_arr_t *monitors);
static void check_diff(monitors_arr_t *monitors);

int main(int argc, const char **argv) {
    cmd_args_t cmd_args = check_args(argc, argv);
    int cmd_res = 0;

    if (cmd_args.mode == daemon_mod) daemonize();

    int signal_fd = initialize_signals();

    monitors_arr_t *monitors;
    sys_v_queue_t  *sys_v_queue;
    command_t       command;

    if (!(monitors = create_monitors_arr())) return 1;
    if (!(sys_v_queue = create_sys_v_queue())) {
        destroy_monitors_arr(monitors);
        return 1;
    }

    monitors->period     = 1000;
    monitors->diff_count = 0;
    monitors->pid        = cmd_args.pid;
    monitors->path       = strdup(cmd_args.path);

    monitors->monitors_arr_ops.check_directory(monitors, cmd_args.path);
    monitors->changes_stack->ops.clear(monitors->changes_stack, NULL);

    monitors->timer_fd = setup_timer(monitors->period);
    if (monitors->timer_fd < 0) {
        destroy_monitors_arr(monitors);
        destroy_sys_v_queue(sys_v_queue);
        return 1;
    }

    struct pollfd fds[FD_POLL_MAX];

    fds[FD_POLL_SIGNAL].fd      = signal_fd;
    fds[FD_POLL_SIGNAL].events  = POLLIN;

    fds[FD_POLL_INOTIFY].fd     = monitors->inotify_fd;
    fds[FD_POLL_INOTIFY].events = POLLIN;

    fds[FD_POLL_TIMER].fd       = monitors->timer_fd;
    fds[FD_POLL_TIMER].events   = POLLIN;

    while (1) {
        if (poll(fds, FD_POLL_MAX, 50) < 0) {
            perror("poll");
            break;
        }
            if (fds[FD_POLL_INOTIFY].revents & POLLIN) {      

            check_changes(monitors);

            if (cmd_res == 1){
                cmd_res = 0;
                monitors->changes_stack->ops.clear(monitors->changes_stack, NULL);
            }
        }

        if (fds[FD_POLL_SIGNAL].revents & POLLIN){
            struct signalfd_siginfo fdsi;
            read(fds[FD_POLL_SIGNAL].fd, &fdsi, sizeof(fdsi));
            break;
        }

        if (fds[FD_POLL_TIMER].revents & POLLIN) {
            check_diff(monitors);
        }

        if (sys_v_queue->sys_v_queue_ops.get_command(sys_v_queue, &command) == 1) {
            cmd_res = complite_command(&command, monitors, sys_v_queue);
            if (cmd_res == -1) break;
        }
    }

    SEND_MSG("DAEMON DESTROYED\n", 1);
    destroy_monitors_arr(monitors);
    shutdown_signals(signal_fd);
    destroy_sys_v_queue(sys_v_queue);
    system("rm -rf /tmp/daemon");
    
    return 0;
}

static void check_changes(monitors_arr_t *monitors){
    char buffer[INOTIFY_BUFFER_SIZE];
    ssize_t length = read(monitors->inotify_fd, buffer, sizeof(buffer));

    if (length > 0) {
        for (char *ptr = buffer; ptr < buffer + length;) {
            struct inotify_event *event = (struct inotify_event *)ptr;
            monitors->monitors_arr_ops.event_process(monitors, event);
            ptr += sizeof(struct inotify_event) + event->len;
        }
    }
}

static void check_diff(monitors_arr_t *monitors){
    uint64_t expirations = 0;
    read(monitors->timer_fd, &expirations, sizeof(expirations));

    if (monitors->changes_stack->size > 0) {
        monitors->diff_count++;
        char diff_path[PATH_MAX];
        snprintf(diff_path, sizeof(diff_path), "/tmp/daemon/dif/%d", monitors->diff_count);

        monitors->changes_stack->ops.clear(monitors->changes_stack, diff_path);

        struct stat st;
        if (stat(diff_path, &st) < 0 || st.st_size == 0) {
            unlink(diff_path);
            monitors->diff_count--;
        }
    }
}
    
static int daemonize() {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }
    if (pid > 0) {
        exit(0);
    }

    if (setsid() < 0) {
        perror("setsid");
        return -1;
    }

    umask(0);

    if (chdir("/") < 0) {
        perror("chdir");
        return -1;
    }

    int dev_null = open("/dev/null", O_RDWR);
    if (dev_null < 0) {
        perror("/dev/null");
        return -1;
    }

    dup2(dev_null, STDIN_FILENO);
    dup2(dev_null, STDOUT_FILENO);
    dup2(dev_null, STDERR_FILENO);

    if (dev_null > STDERR_FILENO) {
        close(dev_null);
    }

    return 0;
}