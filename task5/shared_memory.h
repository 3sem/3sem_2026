#ifndef SHARED_MEMORY_H
#define SHARED_MEMORY_H

#include <stddef.h>
#include <signal.h>

#define BUFFER_SIZE (1024 * 1024) // 1 МБ на один блок данных

#define SIG_DATA_READY SIGUSR1    
#define SIG_BUFFER_FREE SIGUSR2   

typedef struct {
    char buffer[BUFFER_SIZE];
    size_t size;
    int eof;
} SharedData;

#endif // SHARED_MEMORY_H
