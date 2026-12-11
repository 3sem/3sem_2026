#ifndef FILE_SCAN_H
#define FILE_SCAN_H

#include <stdbool.h>
#include <stdint.h>

/* The caller frees the returned path. Returns NULL on failure. */
char* read_process_cwd(long pid);
bool read_process_start_time(long pid,
                             uintmax_t* start_time);

/* Each name is valid during the callback. A false result stops the scan. */
bool visit_regular_files(const char* cwd,
                         bool (*visit)(int directory_fd,
                                       const char* name,
                                       void* context),
                         void* context);
#endif
