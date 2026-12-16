#ifndef BACKUP_H
#define BACKUP_H

#include <limits.h>
#include <stdio.h>

typedef struct {
    char watch_dir[PATH_MAX];
    char store_dir[PATH_MAX];
    int sample;
} Backup;

int BackupInit(Backup* b, const char* watch_dir, const char* data_dir, int pid);
int BackupSample(Backup* b);
void BackupPrint(const Backup* b, int from, int to, FILE* out);
void BackupList(const Backup* b, FILE* out);
int BackupRestore(const Backup* b, int sample, const char* dst_dir);

#endif
