#include "monitor.h"
#include <sys/stat.h>
#include <fcntl.h>


int add_monitor(monitors_arr_t *monitors, const char *path, const char *snap_path){
    if (!monitors || !path || !snap_path) return 1;
    char command[PATH_MAX + 16];

    char *new_path      = strdup(path);
    if (!new_path){
        fprintf(stderr, "strdup error\n");
        return 1;
    }

    char *new_snap_path = strdup(snap_path);
    if (!new_path){
        free(new_snap_path);
        fprintf(stderr, "strdup error\n");
        return 1;
    }

    int   new_wd   = 0;

    if ((new_wd = inotify_add_watch (monitors->inotify_fd, new_path, event_mask)) < 0){
        fprintf (stderr, "Couldn't add monitor in directory '%s': '%s'\n", new_path, strerror (errno));

        free(new_path);
        free(new_snap_path);
        return 1;
    }

    for (int monitor_i = 0; monitor_i < monitors->size; monitor_i++){
        if (monitors->monitors[monitor_i].wd == new_wd){
            sprintf(command, "rm -rf %s", monitors->monitors[monitor_i].snap_path);
            system(command);

            free(monitors->monitors[monitor_i].path);
            free(monitors->monitors[monitor_i].snap_path);

            monitors->monitors[monitor_i].path      = new_path;
            monitors->monitors[monitor_i].snap_path = new_snap_path;

            if (mkdir(monitors->monitors[monitor_i].snap_path, 0755) < 0 && errno != EEXIST) return 1;
            return 0;
        }
    }

    monitors->monitors[monitors->size].path      = new_path;
    monitors->monitors[monitors->size].snap_path = new_snap_path;
    monitors->monitors[monitors->size].wd        = new_wd;

    if (mkdir(monitors->monitors[monitors->size].snap_path, 0755) < 0 && errno != EEXIST) return 1;

    monitors->size++;

    if (monitors->size == monitors->capacity){
        monitors->capacity *= 2;
        monitored_t *new_monitors = realloc(monitors->monitors, sizeof(monitored_t) * monitors->capacity);

        if (!new_monitors){
            fprintf(stderr, "realloc error\n");
            return 1;
        }

        monitors->monitors = new_monitors;
    }

    return 0;
}

static void check_directory_and_snap(monitors_arr_t *monitors, const char *path, const char *snap_path);
static int make_file_system();
static int is_text_file(const char *path);

void check_directory(monitors_arr_t *monitors, const char *path){
    if (!monitors || !path) return;
    if (make_file_system()) return;

    check_directory_and_snap(monitors, path, "/tmp/daemon/snapshot");
}

int make_file_system(){
    system("rm -rf /tmp/daemon");

    if (mkdir("/tmp/daemon"         , 0755) < 0 && errno != EEXIST) return 1;
    if (mkdir("/tmp/daemon/snapshot", 0755) < 0 && errno != EEXIST) return 1;
    if (mkdir("/tmp/daemon/dif"     , 0755) < 0 && errno != EEXIST) return 1;

    return 0;
}

static int copy_file(const char *src, const char *dst);

static void check_directory_and_snap(monitors_arr_t *monitors, const char *path, const char *snap_path) {
    if (!monitors || !path || !snap_path) return;
    DIR *dir = opendir(path);
    if (!dir) { 
        perror(path); 
        return;
    }

    monitors->monitors_arr_ops.add_monitor(monitors, path, snap_path);
    printf("DIR:   %s\n", path);

    char fullpath[PATH_MAX];
    char fullsnappath[PATH_MAX];
    struct stat    info;
    struct dirent *entry;

    errno = 0;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

        snprintf(fullpath    , sizeof(fullpath    ), "%s/%s", path     , entry->d_name);
        snprintf(fullsnappath, sizeof(fullsnappath), "%s/%s", snap_path, entry->d_name);

        if (lstat(fullpath, &info)) {
            perror(fullpath);
            continue;
        }

        if (S_ISDIR(info.st_mode)) {
            check_directory_and_snap(monitors, fullpath, fullsnappath);
        } 
        else if (S_ISREG(info.st_mode)) {
            if (is_text_file(fullpath)){
                monitors->changes_stack->ops.add_change(monitors->changes_stack, fullpath, fullsnappath, IN_CLOSE_WRITE);
            }
        }

        errno = 0;
    }

    if (errno) perror("readdir");
    closedir(dir);
}

static int copy_file(const char *src, const char *dst) {
    int in_fd = open(src, O_RDONLY);
    if (in_fd < 0) return -1;

    int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        close(in_fd);
        return -1;
    }

    char buf[1024];
    ssize_t bytes_read = 0;
    while ((bytes_read = read(in_fd, buf, sizeof(buf))) > 0) {
        write(out_fd, buf, bytes_read);
    }

    close(in_fd);
    close(out_fd);
    return 0;
}

static int is_text_file(const char *path) {
    char cmd[PATH_MAX + 64];
    snprintf(cmd, sizeof(cmd), "file --mime-type -b \"%s\"", path);

    FILE *fp = popen(cmd, "r");
    if (!fp) return 0;

    char mime[128] = {0};
    if (!fgets(mime, sizeof(mime), fp)) {
        pclose(fp);
        return 0;
    }
    pclose(fp);

    if (strncmp(mime, "text/", 5) == 0 || strncmp(mime, "inode/x-empty", 13) == 0) {
        return 1;
    }
    return 0;
}

void event_process(monitors_arr_t *monitors, struct inotify_event *event){
    char fullpath[PATH_MAX];
    char snappath[PATH_MAX + 16];
    char command [PATH_MAX + 32];

    for (int monitor_i = 0; monitor_i < monitors->size; monitor_i++){
        if (monitors->monitors[monitor_i].wd == event->wd){
            if (event->mask & IN_CREATE ) {
                snprintf(fullpath, sizeof(fullpath), "%s/%s", monitors->monitors[monitor_i].path     , event->name);
                snprintf(snappath, sizeof(snappath), "%s/%s", monitors->monitors[monitor_i].snap_path, event->name);

                if (event->mask & IN_ISDIR){
                    add_monitor(monitors, fullpath, snappath);
                }
                else if (is_text_file(fullpath)){
                    monitors->changes_stack->ops.add_change(monitors->changes_stack, fullpath, snappath, IN_CREATE);
                }
            }
            if (event->mask & (IN_MOVED_TO | IN_CLOSE_WRITE)){
                snprintf(fullpath, sizeof(fullpath), "%s/%s", monitors->monitors[monitor_i].path     , event->name);
                snprintf(snappath, sizeof(snappath), "%s/%s", monitors->monitors[monitor_i].snap_path, event->name);

                if (event->mask & IN_ISDIR){
                    check_directory_and_snap(monitors, fullpath, snappath);
                }
                else if (is_text_file(fullpath)){
                    monitors->changes_stack->ops.add_change(monitors->changes_stack, fullpath, snappath, IN_MOVED_TO | IN_CLOSE_WRITE);
                }
            }
            if (event->mask & (IN_DELETE | IN_MOVED_FROM)){
                snprintf(fullpath, sizeof(fullpath), "%s/%s", monitors->monitors[monitor_i].path     , event->name);
                snprintf(snappath, sizeof(snappath), "%s/%s", monitors->monitors[monitor_i].snap_path, event->name);

                if (event->mask & IN_ISDIR){
                    snprintf(command, sizeof(command), "rm -rf \"%s\"", snappath);
                    system(command);
                }
                else if (access(snappath, F_OK) == 0){
                    monitors->changes_stack->ops.add_change(monitors->changes_stack, fullpath, snappath, IN_DELETE);
                }
            }

            return;
        }
    }
}

void destroy_monitors_arr(monitors_arr_t *monitors_arr){
    if (monitors_arr->timer_fd >= 0) close(monitors_arr->timer_fd);

    for (int monitor_i = 0; monitor_i  < monitors_arr->size; monitor_i++){
        free(monitors_arr->monitors[monitor_i].path);
        free(monitors_arr->monitors[monitor_i].snap_path);
        inotify_rm_watch(monitors_arr->inotify_fd, monitors_arr->monitors[monitor_i].wd);
    }
    free(monitors_arr->path);

    close(monitors_arr->inotify_fd);

    free(monitors_arr->monitors);
    destroy_changes_stack(monitors_arr->changes_stack);
    free(monitors_arr);
}

monitors_arr_t *create_monitors_arr(){
    monitors_arr_t *new_monitors_arr = calloc(1, sizeof(monitors_arr_t));
    if (!new_monitors_arr) {
        fprintf(stderr, "memory allocate error\n");
        return NULL;
    }

    new_monitors_arr->size             = 0;
    new_monitors_arr->capacity         = kStartMonitorArrCapacity;
    new_monitors_arr->monitors_arr_ops = default_monitors_arr_ops;
    new_monitors_arr->changes_stack    = create_changes_stack();
    new_monitors_arr->timer_fd         = -1;
    new_monitors_arr->period           = 1000;
    new_monitors_arr->diff_count       = 0;

    new_monitors_arr->monitors = calloc(new_monitors_arr->capacity, sizeof(monitored_t));

    if (!new_monitors_arr->monitors || !new_monitors_arr->changes_stack) {
        fprintf(stderr, "memory allocate error\n");

        destroy_changes_stack(new_monitors_arr->changes_stack);
        free(new_monitors_arr->monitors);
        free(new_monitors_arr);
        return NULL;
    }

    if ((new_monitors_arr->inotify_fd = inotify_init()) < 0){
        fprintf (stderr, "fd error");

        destroy_changes_stack(new_monitors_arr->changes_stack);
        free(new_monitors_arr->monitors);
        free(new_monitors_arr);
        return NULL;
    }

    return new_monitors_arr;
}


int add_change(changes_stack_t *self, const char *path, const char *snappath, int change) {
    if (!self || !path || !snappath) return 1;

    for (size_t i = 0; i < self->size; i++) {
        if (strcmp(self->paths[i].fullpath, path) == 0) {

            self->paths[i].change = change;
            return 0;
        }
    }

    self->paths[self->size].fullpath = strdup(path);
    if (!self->paths[self->size].fullpath) return 1;

    self->paths[self->size].snappath = strdup(snappath);
    if (!self->paths[self->size].snappath) {
        free(self->paths[self->size].fullpath);
        return 1;
    }

    self->paths[self->size].change = change;

    self->size++;

    if (self->size == self->capacity) {
        size_t new_cap = self->capacity * 2;
        change_item_t *new_paths = realloc(self->paths, sizeof(change_item_t) * new_cap);
        if (!new_paths) {
            perror("realloc");
            return 1;
        }
        self->paths    = new_paths;
        self->capacity = new_cap;
    }

    return 0;
}

int clear_stack(changes_stack_t *self, const char *diff_name) {
    if (!self) return 1;
    if (self->size == 0) return 0;

    char command[PATH_MAX * 3 + 64];

    for (size_t i = 0; i < self->size; i++) {
        if (self->paths[i].change & (IN_DELETE | IN_MOVED_FROM)) {
            if (diff_name) {
                FILE *fp = fopen(diff_name, "a");
                if (fp) {
                    fprintf(fp, "DELETE FILE %s\n", self->paths[i].fullpath);
                    fclose(fp);
                }
                snprintf(command, sizeof(command), "diff -uN \"%s\" /dev/null >> \"%s\"",
                         self->paths[i].snappath, diff_name);
                system(command);
            }
            unlink(self->paths[i].snappath);
        }
        else if (self->paths[i].change & (IN_MOVED_TO | IN_CLOSE_WRITE)) {
            if (access(self->paths[i].snappath , F_OK)) goto FILE_WAS_CREATED;
            if (diff_name) {
                snprintf(command, sizeof(command), "diff -uN \"%s\" \"%s\" >> \"%s\"",
                         self->paths[i].snappath, self->paths[i].fullpath, diff_name);
                system(command);
                }
            copy_file(self->paths[i].fullpath, self->paths[i].snappath);
        }
        else if (self->paths[i].change & IN_CREATE) {
FILE_WAS_CREATED:
            if (diff_name) {
                FILE *fp = fopen(diff_name, "a");
                if (fp) {
                    fprintf(fp, "CREAT FILE %s\n", self->paths[i].fullpath);
                    fclose(fp);
                }
                snprintf(command, sizeof(command), "diff -uN \"%s\" \"%s\" >> \"%s\"",
                         self->paths[i].snappath, self->paths[i].fullpath, diff_name);
                system(command);
            }

            copy_file(self->paths[i].fullpath, self->paths[i].snappath);
      }

        free(self->paths[i].fullpath);
        free(self->paths[i].snappath);
    }
    self->size = 0;

    return 0;
}

changes_stack_t *create_changes_stack() {
    changes_stack_t *stack = calloc(1, sizeof(changes_stack_t));
    if (!stack) {
        perror("calloc");
        return NULL;
    }

    stack->capacity = INITIAL_STACK_CAPACITY;
    stack->size     = 0;
    stack->ops      = default_changes_stack_ops;

    stack->paths = calloc(1, sizeof(change_item_t) * stack->capacity);
    if (!stack->paths) {
        perror("calloc");
        free(stack);
        return NULL;
    }

    return stack;
}

void destroy_changes_stack(changes_stack_t *self) {
    if (!self) return;

    for (int i = 0; i < self->size; i++){
        free(self->paths[i].fullpath);
        free(self->paths[i].snappath);
    }

    free(self->paths);
    free(self);
}