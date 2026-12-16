#ifndef UTIL_H
#define UTIL_H

#include <sys/stat.h>

int CopyFile(const char* src, const char* dst);
int MakeParentDirs(const char* path);
int EnsureDir(const char* dir_path);
int ClearDir(const char* dir_path);
void RemoveEmptyParents(const char* file_path, const char* stop_dir);
int FileExists(const char* path);
int IsTextFile(const char* path);
int RunCommand(char* const argv[], const char* out_path);
long long MtimeNs(const struct stat* st);
void TimeString(char* buf, int size);

#endif