#ifndef FILE_TREE_H
#define FILE_TREE_H

#include <stdbool.h>
#include <stdint.h>

/* The caller frees the returned paths. */
char* join_path(const char* directory,
                const char* name);
char* numbered_path(const char* directory,
                    const char* prefix,
                    uintmax_t number);

/* Removes a tree without following symbolic links. */
bool remove_file_tree(int parent_fd,
                      const char* name);

#endif
