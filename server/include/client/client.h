#ifndef CLIENT_CLIENT_H
#define CLIENT_CLIENT_H

#include <stdbool.h>

bool download_file(const char* command_fifo,
                   const char* filename,
                   const char* output_path);

#endif
