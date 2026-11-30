#ifndef BACKUP_H
#define BACKUP_H

#include <sys/stat.h>

struct FTW;

#include "consts.h"

errorCode_t makeSamplesDir (const char *backupPath);

errorCode_t backupEntry(const char *source, const char *destination);

errorCode_t backupDir(const char *source, const char *destination);

errorCode_t backupSubdir(const char *srcDir, const char *backupPath,
                                const char *subDirName);

errorCode_t backupPrevious(const char *backupPath);

errorCode_t initBackup(const char *srcDir, const char *backupPath, char *absBackupPath);

errorCode_t samplePath(char *path, const char *backupPath, unsigned long number,
                              const char *extension);

int removeEntry(const char *path, const struct stat *info,
                       int type, struct FTW *position);

errorCode_t saveDiff(const char *backupPath, const char *path);

errorCode_t saveTime(const char *path);

errorCode_t replacePrevious(const char *previous, const char *next, const char *old);

errorCode_t saveSample(const char *srcDir, const char *backupPath, unsigned long number);

errorCode_t printSample(const char *backupPath, unsigned long number);

#endif
