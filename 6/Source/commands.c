#include "commands.h"
#include <sys/timerfd.h>
#include <fcntl.h>

static void get_info        (command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);
static void put_new_pid     (command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);
static void put_new_per     (command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);
static void print_last_diff (command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);
static void print_hist_diffs(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);
static int  undo_diffs      (command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue);

int complite_command(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue){
    switch (command->mtype){
        case CMD_FINISH:
            return -1;
            break;
        case CMD_GET_INFO:
            get_info(command, monitors, sys_v_queue);
            break;
        case CMD_NEW_PID:
            put_new_pid(command, monitors, sys_v_queue);
            break;
        case CMD_NEW_PERIOD:
            put_new_per(command, monitors, sys_v_queue);
            break;
        case CMD_LAST:
            print_last_diff(command, monitors, sys_v_queue);
            break;
        case CMD_HIST:
            print_hist_diffs(command, monitors, sys_v_queue);
            break;
        case CMD_BACK:
            return undo_diffs(command, monitors, sys_v_queue);
            break;
    }

    return 0;
}

static int undo_diffs      (command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue){\
    char cmd[PATH_MAX];

    if (monitors->diff_count <= 0) {
        SEND_MSG("No diffs yet\n", 1);
        return 0;
    }

    if (command->num <= 0) {
        SEND_MSG("ERROR: count must be > 0\n", 1); 
        return 0;
    }

    int end_idx = monitors->diff_count - command->num;

    if (end_idx < 0) end_idx = 0;

    for (int i = monitors->diff_count; i > end_idx; i--) {
        snprintf(cmd, sizeof(cmd), "cd \"%s\" && patch -R -f -p4 < /tmp/daemon/dif/%d", monitors->path, i);
        system(cmd);

        snprintf(cmd, sizeof(cmd), "/tmp/daemon/dif/%d", i);
        unlink(cmd);
    }

    snprintf(cmd, sizeof(cmd), "UNDO %d DIFFS", monitors->diff_count - end_idx);
    monitors->diff_count = end_idx;

    SEND_MSG(cmd, 1);

    return 1;
}

void put_new_pid(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue){
    char msg[1024];
    char pathname[1024];
    char new_path[PATH_MAX];

    snprintf(pathname, sizeof(pathname), "/proc/%d/cwd", command->num);
    ssize_t len = readlink(pathname, new_path, PATH_MAX - 1);
    new_path[len] = '\0';
    free(monitors->path);
    monitors->path = strdup(new_path);

    if (len < 1) {
        SEND_MSG("ERROR PID\n", 1);
        return;
    }

    monitors->changes_stack->ops.clear(monitors->changes_stack, NULL);

    system("rm -rf /tmp/daemon/");
    for (int i = 0; i < monitors->size; i++){
        inotify_rm_watch(monitors->inotify_fd, monitors->monitors[i].wd);
        free(monitors->monitors[i].path);
        free(monitors->monitors[i].snap_path);
    }

    monitors->size       = 0;
    monitors->diff_count = 0;
    monitors->pid        = command->num;

    monitors->monitors_arr_ops.check_directory(monitors, monitors->path);
    monitors->changes_stack->ops.clear(monitors->changes_stack, NULL);

    sprintf(msg, "PID SWITCHED TO: %d\n", monitors->pid);
    SEND_MSG(msg, 1);
}

static void print_last_diff(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue){
    if (monitors->diff_count <= 0) {
        SEND_MSG("No diffs yet\n", 1);
        return;
    }

    char diff_path[PATH_MAX];
    snprintf(diff_path, sizeof(diff_path), "/tmp/daemon/dif/%d", monitors->diff_count);

    int fd = open(diff_path, O_RDONLY);
    if (fd < 0) {
        perror(diff_path);
        SEND_MSG("ERROR: failed to open last diff\n", 1);
        return;
    }

    SEND_FILE(fd, 1);
    close(fd);
}

static void print_hist_diffs(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue) {
    if (monitors->diff_count <= 0) {
        SEND_MSG("No diffs yet\n", 1);
        return;
    }

    if (command->num <= 0) {
        SEND_MSG("ERROR: count must be > 0\n", 1);
        return;
    }

    int start_idx = monitors->diff_count - command->num + 1;
    if (start_idx < 1) {
        start_idx = 1;
    }

    char diff_path[PATH_MAX];
    for (int i = start_idx; i <= monitors->diff_count; i++) {
        snprintf(diff_path, sizeof(diff_path), "/tmp/daemon/dif/%d", i);

        int fd = open(diff_path, O_RDONLY);
        if (fd < 0) {
            perror(diff_path);
            continue;
        }

        int is_last = (i == monitors->diff_count) ? 1 : 0;
        SEND_FILE(fd, is_last);
        close(fd);
    }
}


void get_info(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue){
    char msg[1024];
    sprintf(msg, "DAEMON INFO:\n"
                 "\tpath to file : %s\n"
                 "\tprocces pid  : %d\n"
                 "\tdaemon pid   : %d\n"
                 "\tperiod diffs : %d\n"
                 "\tdiff count   : %d\n", monitors->monitors[0].path, monitors->pid, getpid(), monitors->period, monitors->diff_count);
    SEND_MSG(msg, 1);
}

void put_new_per(command_t *command, monitors_arr_t *monitors, sys_v_queue_t *sys_v_queue) {
    char msg[1024];

    if (!command || !monitors) return;

    if (command->num <= 0) {
        SEND_MSG("ERROR: period must be > 0\n", 1);
        return;
    }

    struct itimerspec ts = {0};
    ts.it_interval.tv_sec  = command->num / 1000;
    ts.it_interval.tv_nsec = (command->num % 1000) * 1000000L;
    ts.it_value            = ts.it_interval;

    if (timerfd_settime(monitors->timer_fd, 0, &ts, NULL) < 0) {
        perror("timerfd_settime");
        SEND_MSG("ERROR: failed to update timer\n", 1);
        return;
    }

    monitors->period = command->num;
    snprintf(msg, sizeof(msg), "PERIOD SWITCHED TO: %d\n", monitors->period);
    SEND_MSG(msg, 1);
}

void print_fd(int fd) {
    if (fd < 0) return;

    char buf[1024];
    ssize_t bytes_read = 0;

    while ((bytes_read = read(fd, buf, sizeof(buf) - 1)) > 0) {
        buf[bytes_read] = '\0';
        printf("%s", buf);
    }
}
