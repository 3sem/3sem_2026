#ifndef MAPS_H
#define MAPS_H

#include <stdio.h>
#include <sys/types.h>

typedef struct {
    char **lines;
    size_t count;
    size_t capacity;
} Maps;

typedef struct {
    Maps current;
    FILE *log;
    unsigned long number;
    off_t last_offset;
    int pid;
    int period;
} Monitor;

void free_maps(Maps *maps);
int sample(Monitor *monitor, int pid, int required);
int history(Monitor *monitor, unsigned long count, FILE *output);
int replay(FILE *log, unsigned long target, FILE *output);

#endif
