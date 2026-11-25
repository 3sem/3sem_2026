#ifndef BACKUP_H
#define BACKUP_H

#include "consts.h"

errorCode_t backupFile(const char *srcPath, const char *dstPath);

errorCode_t backupDir(const char *srcPath, const char *dstPath);

#endif
