#ifndef FILE_PROCESSING_H
#define FILE_PROCESSING_H

#include <stdbool.h>

enum file_kind {
    FILE_KIND_TEXT,
    FILE_KIND_BINARY,
    FILE_KIND_ERROR,
};

enum file_kind classify_file(int directory_fd,
                             const char* name);

/* Creates a new snapshot file and leaves existing files intact. */
bool copy_regular_file(int source_directory_fd,
                       int snapshot_directory_fd,
                       const char* name);

#endif
