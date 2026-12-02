#ifndef MONITOR_H_
#define MONITOR_H_

#include <stdio.h>
#include <sys/inotify.h> 
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#define INITIAL_STACK_CAPACITY 16

static int event_mask = (
   IN_CLOSE_WRITE   |
   IN_CREATE        |
   IN_DELETE        |
   IN_MOVED_FROM    |
   IN_MOVED_TO
);

typedef struct changes_stack changes_stack_t;
typedef struct monitors_arr monitors_arr_t;


typedef struct{
    int (*add_change)(changes_stack_t *, const char *, const char *, int);
    int (*clear)     (changes_stack_t *, const char *);
} changes_stack_ops;

typedef struct {
    int  change;
    char *fullpath;
    char *snappath;
} change_item_t;


struct changes_stack {
    size_t         capacity;
    size_t         size;
    change_item_t *paths;

    changes_stack_ops ops;
};

int add_change(changes_stack_t *self, const char *path, const char *snappath, int change);
int clear_stack(changes_stack_t *self, const char *diff_name);

static const changes_stack_ops default_changes_stack_ops = {
    .add_change = add_change,
    .clear      = clear_stack,
};

changes_stack_t *create_changes_stack();
void destroy_changes_stack(changes_stack_t *self);







typedef struct{
    void (*check_directory)(monitors_arr_t *, const char *);
    int  (*add_monitor    )(monitors_arr_t *, const char *, const char *);
    void (*event_process  )(monitors_arr_t *, struct inotify_event *);
} monitors_arr_ops;

typedef struct {
  char *path;
  char *snap_path;
  int wd;
} monitored_t;

struct monitors_arr{
    monitored_t *monitors;
    size_t       size;
    size_t       capacity;

    changes_stack_t *changes_stack;

    int          inotify_fd;
    int          timer_fd;

    int          diff_count;
    pid_t        pid;
    int          period;
    char        *path;

    monitors_arr_ops monitors_arr_ops;
};

static const int kStartMonitorArrCapacity = 16;

void check_directory(monitors_arr_t *self, const char *path);
int  add_monitor    (monitors_arr_t *self, const char *path, const char *snap_path);
void event_process  (monitors_arr_t *self, struct inotify_event *event);


static const monitors_arr_ops default_monitors_arr_ops = {
    .check_directory = check_directory,
    .add_monitor     = add_monitor,
    .event_process   = event_process,
};

void destroy_monitors_arr(monitors_arr_t *monitors_arr);
monitors_arr_t *create_monitors_arr();

#endif