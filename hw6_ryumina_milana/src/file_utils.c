#include "common_defs.h"
#include "file_utils.h"

#include <stdbool.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <limits.h>

bool is_text_file(const char *filename) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "file --mime-type -b \"%s\" 2>/dev/null", filename);

    FILE *fp = popen(cmd, "r");
    if (fp == NULL) {
        return false;
    }

    char mime_type[256] = {0};
    if (fgets(mime_type, sizeof(mime_type), fp) != NULL) {
        pclose(fp);
        // Если тип содержит "text/", значит это текстовый файл
        if (strstr(mime_type, "text/") != NULL) {
            return true;
        }
        // Иногда plain text определяется как application/x-empty или подобное
        if (strstr(mime_type, "empty") != NULL) {
            return true;
        }
    } else {
        pclose(fp);
    }
    return false;
}

size_t search_files_in_dir(const char *path, char ***files) {
    size_t count = 0;
    DIR *dir = opendir(path);
    if (dir == NULL) return count;

    char fullpath[PATH_MAX] = "";
    struct stat info;
    struct dirent *e;

    while ((e = readdir(dir))) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;

        snprintf(fullpath, sizeof(fullpath), "%s/%s", path, e->d_name);
        if (stat(fullpath, &info) != 0) continue;

        if (S_ISDIR(info.st_mode)) {
            count += search_files_in_dir(fullpath, files);
        } else if (S_ISREG(info.st_mode)) {
            // Пропускаем лог-файл демона
            if (strcmp(e->d_name, "debug.log") == 0) continue;

            if (is_text_file(fullpath)) {
                *files = (char**)realloc(*files, (count + 1) * sizeof(char*));
                (*files)[count] = strdup(fullpath);
                count++;
            }
        }
    }
    closedir(dir);
    return count;
}