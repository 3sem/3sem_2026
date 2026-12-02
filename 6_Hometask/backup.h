#ifndef BACKUP_H
#define BACKUP_H

#include <stdbool.h>
#include <sys/stat.h>

#include "consts.h"

typedef struct FileState {
    char *path;
    struct stat info;
    struct FileState *next;
} FileState;

typedef struct {
    const FileState *previousFiles;
    FileState *currentFiles;
    const char *sourceDir;
    const char *previousDir;
} BackupState;

const FileState *findFileState(const FileState *files, const char *path);

bool isFileUnchanged(const FileState *previous, const struct stat *info);

errorCode_t rememberFile(BackupState *state, const char *path, const struct stat *info);

void freeFileStates(FileState *files);

errorCode_t makeSamplesDir (const char *backupPath);

errorCode_t backupEntry(const char *source, const char *destination, BackupState *state);

errorCode_t backupDir(const char *source, const char *destination, BackupState *state);

errorCode_t backupSubdir(const char *srcDir, const char *backupPath,
                         const char *subDirName, BackupState *state);

errorCode_t backupPrevious(const char *backupPath);

errorCode_t initBackup(const char *srcDir, const char *backupPath, char *absBackupPath,
                       FileState **files);

errorCode_t samplePath(char *path, const char *backupPath, unsigned long number,
                              const char *extension);

errorCode_t saveDiff(const char *backupPath, const char *path);

errorCode_t saveTime(const char *path);

errorCode_t replacePrevious(const char *previous, const char *next, const char *old);

errorCode_t saveSample(const char *srcDir, const char *backupPath, unsigned long number,
                       FileState **files);

errorCode_t printSample(const char *backupPath, unsigned long number);

errorCode_t applyPatch(const char *directory, const char *patchPath);

errorCode_t restoreBackup(const char *backupPath, unsigned long number,
                          const char *destination);

#endif
