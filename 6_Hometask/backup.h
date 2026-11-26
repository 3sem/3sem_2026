#ifndef BACKUP_H
#define BACKUP_H

#include "consts.h"

errorCode_t backupFile(const char *srcPath, const char *dstPath);

errorCode_t backupDir(const char *srcPath, const char *dstPath);

errorCode_t initBackup(const char *sourceDir, const char *backupDirPath);

errorCode_t sampleFile(const char *previousPath,
                       const char *currentPath,
                       const char *diffPath);

errorCode_t sampleDirectory(const char *previousDir,
                            const char *currentDir,
                            const char *sampleDir);

#endif
