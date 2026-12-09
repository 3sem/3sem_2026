#include "common.h"
#include "file.h"
#include <ctype.h>

#include <string.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <dirent.h>
#include <string.h>
#include <limits.h>

bool is_text_file(const char *filename) {
    const char *ext = strrchr(filename, '.');
    if (ext == NULL) {
        return false; // Нет расширения — считаем не текстовым (или true, по желанию)
    }
    
    // Список текстовых расширений
    const char *text_exts[] = {".txt", ".c", ".h", ".log", ".md", ".json", ".xml", ".html", ".css", ".js", ".py", ".sh", NULL};
    
    for (int i = 0; text_exts[i] != NULL; i++) {
        if (strcmp(ext, text_exts[i]) == 0) {
            return true;
        }
    }
    return false;
}

size_t search_files_in_dir(const char *path, char ***files) {
    size_t count = 0;

    DIR *dir = opendir(path);
    if (dir == NULL) {
        fprintf(stderr, "failed to open dir: %s\n", path);
        return count;
    }

    char fullpath[PATH_MAX] = "";
    struct stat info;
    struct dirent *e;

     while ((e = readdir(dir))) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }

        snprintf(fullpath, sizeof(fullpath), "%s/%s", path, e->d_name);

        if (stat(fullpath, &info) != 0) {
            continue;
        }

        if (S_ISDIR(info.st_mode)) {
            search_files_in_dir(fullpath, files);
        } else if (S_ISREG(info.st_mode)) {
            // Skip debug.log files created by the daemon
            const char *basename = strrchr(fullpath, '/');
            if (basename != NULL) {
                basename++; // Skip the '/'
            } else {
                basename = fullpath;
            }
            if (strcmp(basename, "debug.log") == 0) {
                continue;
            }

            if (is_text_file(fullpath)) {
                *files = (char**)realloc(*files, (count + 1) * sizeof(char*));
                if (*files == NULL) {
                    perror("realloc");
                    closedir(dir);
                    return count;
                }

                (*files)[count] = strdup(fullpath);
                if ((*files)[count] == NULL) {
                    perror("strdup");
                    closedir(dir);
                    return count;
                }

                (count)++;
            }
        }
    }

    closedir(dir);

    return count;
}

