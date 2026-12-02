#ifndef MAPS_DIFF_H
#define MAPS_DIFF_H

#include "common.h"

typedef struct {
    char **lines;
    size_t count;
} Snapshot;

typedef struct DiffNode {
    int id;
    char timestamp[32];
    pid_t pid;
    char *forward_diff;   // Прямой diff
    char *reverse_diff;   // Обратный diff
    struct DiffNode *prev;
    struct DiffNode *next;
} DiffNode;

void history_init(void);
void history_take_sample(pid_t pid);
void history_reset_baseline(void);
void history_cleanup(void);

void history_get_last(char *out, size_t max_len);
void history_get_k_back(int k, char *out, size_t max_len);
void history_play(int k, int reverse, char *out, size_t max_len);
void history_restore_step(int target_id, char *out, size_t max_len);

#endif 

