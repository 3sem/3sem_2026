#define _GNU_SOURCE

#include "monitor/monitor_report.h"
#include "files/file_tree.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool stream_history_file(FILE* reply,
                                const char* path) {
    FILE* file = fopen(path, "re");
    if (file == NULL) {
        perror(path);
        return false;
    }

    bool success = true;
    char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        if (fwrite(buffer, 1, count, reply) != count) {
            success = false;
            break;
        }
    }
    if (ferror(file)) {
        perror(path);
        success = false;
    }
    if (fclose(file) == EOF) {
        perror(path);
        success = false;
    }
    return success;
}

static bool show_sample_operations(FILE* reply,
                                   const char* sample) {
    char* path = join_path(sample, "operations");
    if (path == NULL)
        return false;
    FILE* operations = fopen(path, "re");
    if (operations == NULL)
        perror(path);
    free(path);
    if (operations == NULL)
        return false;

    char* operation = NULL;
    char* name = NULL;
    size_t operation_capacity = 0;
    size_t name_capacity = 0;
    bool success = true;

    while (true) {
        ssize_t operation_length = getdelim(&operation, &operation_capacity, '\0', operations);
        if (operation_length == -1) {
            success = feof(operations) && !ferror(operations);
            break;
        }
        ssize_t name_length = getdelim(&name, &name_capacity, '\0', operations);
        if (operation_length < 2 || operation[operation_length - 1] != '\0' || name_length < 2 || name[name_length - 1] != '\0' ||
            strchr(name, '/') != NULL || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            success = false;
            break;
        }

        const char* subdirectory;
        if (strcmp(operation, "CREATE") == 0)
            subdirectory = "created";
        else if (strcmp(operation, "MODIFY") == 0)
            subdirectory = "patches";
        else if (strcmp(operation, "DELETE") == 0)
            subdirectory = NULL;
        else {
            success = false;
            break;
        }
        if (fprintf(reply, "%s %s\n", operation, name) < 0) {
            success = false;
            break;
        }

        if (subdirectory != NULL) {
            char* payload = NULL;
            if (asprintf(&payload, "%s/%s/%s", sample, subdirectory, name) < 0) {
                perror("Could not allocate the sample payload path");
                success = false;
                break;
            }
            success = stream_history_file(reply, payload) && fputc('\n', reply) != EOF;
            free(payload);
            if (!success)
                break;
        }
    }

    free(name);
    free(operation);
    if (fclose(operations) == EOF)
        success = false;
    return success;
}

bool show_recent_samples(struct monitor_history_view history,
                         uintmax_t count,
                         FILE* reply) {
    uintmax_t available = history.latest_number - history.base_number;
    if (available == 0)
        return fputs("No samples available\n", reply) >= 0;
    if (count > available)
        count = available;

    uintmax_t number = history.latest_number - count + 1;
    for (uintmax_t index = 0; index < count; ++index, ++number) {
        char* sample = numbered_path(history.directory, "sample", number);
        if (sample == NULL)
            return false;
        char* timestamp = join_path(sample, "timestamp");
        bool success = timestamp != NULL && fprintf(reply, "sample-%ju ", number) >= 0 && stream_history_file(reply, timestamp) &&
                       show_sample_operations(reply, sample);
        free(timestamp);
        free(sample);
        if (!success)
            return false;
    }
    return true;
}
