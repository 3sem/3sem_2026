#ifndef COMMON_H
#define COMMON_H

#define MAX_THREADS 64
#define SHM_KEY 0x4242

typedef struct {
    int num_threads;
    long total_points;
    long thread_points[MAX_THREADS];
    double results[MAX_THREADS];
} shm_data_t;

#endif