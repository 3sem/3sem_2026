#ifndef SNAPSHOT_RESTORE_H
#define SNAPSHOT_RESTORE_H

#include <stdbool.h>

/* Applies samples in argument order and publishes a new output directory. */
bool restore_snapshot(const char* base_directory,
                      const char* output_directory,
                      int sample_count,
                      char* const sample_directories[]);

#endif
