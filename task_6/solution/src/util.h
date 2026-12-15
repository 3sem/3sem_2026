#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>

void log_use_syslog(int on);
void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log_close(void);

long long now_ms(void);
void format_time(char *buf, size_t size);

int run_prog(char *const argv[], int out_fd);
int run_capture(char *const argv[], char *buf, size_t size);
int is_text_file(const char *path);

int copy_file(const char *src, const char *dst);
int remove_tree(const char *path);
int write_all(int fd, const void *buf, size_t n);

#endif
