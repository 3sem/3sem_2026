#ifndef FILE_FUNCS_H
#define FILE_FUNCS_H

#include <stdbool.h>
#include <stdio.h>

#include "consts.h"

bool directoryContains(const char *directory, const char *path);

errorCode_t expandPath(char *path, const char *directory, const char *name);

errorCode_t removeTree(const char *path);

errorCode_t makeDirectory(const char *path);

FILE *openFile(const char *path, const char *mode);

errorCode_t copyStream(FILE *source, FILE *destination);

errorCode_t closeFile(FILE *file, const char *path, errorCode_t error);

errorCode_t cpFile(const char *source, const char *destination);

errorCode_t printFile(const char *path);

errorCode_t getProcessWorkingDir(long pid, char *path);

errorCode_t saveProcessStat(long pid, const char *backupPath);

#endif
