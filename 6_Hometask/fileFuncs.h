#ifndef FILE_FUNCS_H
#define FILE_FUNCS_H

#include "consts.h"

errorCode_t cpFile(const char *srcFilePath, const char *dstFilePath);

errorCode_t getProcessWorkingDir(long pid, char *cwd);

#endif
