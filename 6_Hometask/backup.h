#ifndef BACKUP_H
#define BACKUP_H

#include "consts.h"

errorCode_t initBackup(const char *sourceDir, const char *backupPath, char *absolutePath);
errorCode_t saveSample(const char *sourceDir, const char *backupPath, unsigned long number);
errorCode_t printSample(const char *backupPath, unsigned long number);
errorCode_t makeSamplesDir (const char *backupPath);

#endif
