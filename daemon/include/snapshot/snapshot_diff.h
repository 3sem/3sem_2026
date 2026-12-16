#ifndef SNAPSHOT_DIFF_H
#define SNAPSHOT_DIFF_H

#include <stdbool.h>

enum snapshot_diff_result {
    SNAPSHOT_DIFF_EQUAL = 0,
    SNAPSHOT_DIFF_CHANGED = 1,
    SNAPSHOT_DIFF_ERROR = 2,
};

/* Writes a unified diff to standard output. */
enum snapshot_diff_result compare_snapshot_files(const char* old_path,
                                                 const char* new_path);

/* Compares the regular files in two snapshot directories. */
enum snapshot_diff_result compare_snapshots(const char* old_directory,
                                            const char* new_directory);

/* Saves the transition between two snapshots in a new sample directory. */
bool save_snapshot_sample(const char* old_directory,
                          const char* new_directory,
                          const char* sample_directory);

#endif
