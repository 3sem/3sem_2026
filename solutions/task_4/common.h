#ifndef COMMON_H
#define COMMON_H

#define MAX_THREADS 128

typedef struct {
    int threads;
    unsigned long long points;
    unsigned long long cell_points[MAX_THREADS];
    unsigned long long cell_hits[MAX_THREADS];
    double seconds;
} shared_data;

#endif
