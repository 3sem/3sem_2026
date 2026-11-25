#ifndef FILE_FUNCS_H
#define FILE_FUNCS_H

#include <stddef.h>

int cpFile(const char *srcFilePath, const char *dstFilePath);

int getProcessWorkingDir(long pid, char *cwd, size_t cwdSize);

#endif
