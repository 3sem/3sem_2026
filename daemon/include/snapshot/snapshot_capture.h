#ifndef SNAPSHOT_CAPTURE_H
#define SNAPSHOT_CAPTURE_H

#include <stdbool.h>
#include <stdint.h>

bool capture_snapshot(long pid,
                      uintmax_t expected_start_time,
                      const char* path);

#endif
