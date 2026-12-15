#define _POSIX_C_SOURCE 200809L
#include "maps.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void free_maps(Maps *maps)
{
    for (size_t index = 0; index < maps->count; ++index)
        free(maps->lines[index]);
    free(maps->lines);
    *maps = (Maps){0};
}

static int change(Maps *maps, const char *line, int add)
{
    size_t left = 0;
    size_t right = maps->count;
    while (left < right) {
        size_t middle = left + (right - left) / 2;
        if (strcmp(maps->lines[middle], line) < 0)
            left = middle + 1;
        else
            right = middle;
    }

    int found = left < maps->count && strcmp(maps->lines[left], line) == 0;
    if (found == add) {
        errno = EINVAL;
        return -1;
    }
    if (!add) {
        free(maps->lines[left]);
        --maps->count;
        memmove(maps->lines + left, maps->lines + left + 1,
                (maps->count - left) * sizeof(char *));
        return 0;
    }
    if (maps->count == maps->capacity) {
        size_t capacity = maps->capacity ? maps->capacity * 2 : 32;
        char **lines = realloc(maps->lines, capacity * sizeof(char *));
        if (!lines)
            return -1;
        maps->lines = lines;
        maps->capacity = capacity;
    }
    char *copy = strdup(line);
    if (!copy)
        return -1;
    memmove(maps->lines + left + 1, maps->lines + left,
            (maps->count - left) * sizeof(char *));
    maps->lines[left] = copy;
    ++maps->count;
    return 0;
}

static int read_maps(int pid, Maps *maps)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    FILE *source = fopen(path, "r");
    if (!source)
        return -1;

    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, source) != -1) {
        if (change(maps, line, 1) == -1)
            break;
    }
    int error = feof(source) ? 0 : errno;
    free(line);
    fclose(source);
    if (error) {
        errno = error;
        return -1;
    }
    return 0;
}

static void write_changes(FILE *log, const Maps *before, const Maps *after)
{
    size_t old = 0;
    size_t next = 0;
    while (old < before->count || next < after->count) {
        int order;
        if (old == before->count)
            order = 1;
        else if (next == after->count)
            order = -1;
        else
            order = strcmp(before->lines[old], after->lines[next]);

        if (order < 0)
            fprintf(log, "-%s", before->lines[old++]);
        else if (order > 0)
            fprintf(log, "+%s", after->lines[next++]);
        else {
            ++old;
            ++next;
        }
    }
}

int sample(Monitor *monitor, int pid, int required)
{
    Maps next = {0};
    int error = 0;
    if (read_maps(pid, &next) == -1) {
        error = errno;
        free_maps(&next);
        if (required) {
            errno = error;
            return -1;
        }
    }

    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    FILE *log = monitor->log;
    if (fseeko(log, 0, SEEK_END) == -1 || (monitor->last_offset = ftello(log)) == -1) {
        free_maps(&next);
        return -2;
    }
    fprintf(log, "@ %lu pid=%d time=%lld.%03ld\n", ++monitor->number, pid,
            (long long)now.tv_sec, now.tv_nsec / 1000000);
    if (error)
        fprintf(log, "! %s\n", strerror(error));
    write_changes(log, &monitor->current, &next);
    free_maps(&monitor->current);
    monitor->current = next;
    monitor->pid = pid;
    if (fflush(log) == EOF || ferror(log))
        return -2;
    return 0;
}

int history(Monitor *monitor, unsigned long count, FILE *output)
{
    unsigned long first = monitor->number > count ? monitor->number - count + 1 : 1;
    off_t start = count == 1 ? monitor->last_offset : 0;
    if (fseeko(monitor->log, start, SEEK_SET) == -1)
        return -1;

    char *line = NULL;
    size_t capacity = 0;
    unsigned long number = 0;
    while (getline(&line, &capacity, monitor->log) != -1) {
        if (line[0] == '@')
            sscanf(line, "@ %lu", &number);
        if (number >= first && fputs(line, output) == EOF)
            break;
    }
    free(line);
    return feof(monitor->log) && !ferror(output) ? 0 : -1;
}

int replay(FILE *log, unsigned long target, FILE *output)
{
    if (fseeko(log, 0, SEEK_SET) == -1)
        return -1;
    Maps maps = {0};
    char *line = NULL;
    size_t capacity = 0;
    unsigned long number = 0;
    char header[128] = {0};
    char problem[256] = {0};
    int result = -1;
    while (getline(&line, &capacity, log) != -1) {
        if (line[0] == '@') {
            if (target && number == target)
                break;
            if (sscanf(line, "@ %lu", &number) != 1)
                goto done;
            snprintf(header, sizeof(header), "%s", line);
            problem[0] = '\0';
        } else if (line[0] == '!') {
            snprintf(problem, sizeof(problem), "%s", line);
        } else if (line[0] == '+' || line[0] == '-') {
            if (change(&maps, line + 1, line[0] == '+') == -1)
                goto done;
        } else {
            goto done;
        }
    }
    if (ferror(log) || !number || (target && number != target))
        goto done;
    fputs(header, output);
    fputs(problem, output);
    for (size_t index = 0; index < maps.count; ++index)
        fputs(maps.lines[index], output);
    result = ferror(output) ? -1 : 0;
done:
    free(line);
    free_maps(&maps);
    return result;
}
