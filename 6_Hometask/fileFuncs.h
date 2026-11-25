#ifndef FILE_FUNCS_H
#define FILE_FUNCS_H

#include "consts.h"

errorCode_t cpFile(const char *srcFilePath, const char *dstFilePath);

errorCode_t getProcessWorkingDir(long pid, char *cwd);

errorCode_t createDiff(const char* oldPath,
                       const char* newPath,
                       const char* diffPath);

errorCode_t applyDiff(const char *filePath, const char *diffPath);

#endif
