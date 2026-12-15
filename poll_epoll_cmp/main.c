#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "benchmark.h"

static bool parseNumber(const char *text, long *number) {
    assert(text);
    assert(number);

    char *end = NULL;
    errno = 0;
    *number = strtol(text, &end, 10);
    return errno == 0 && end != text && *end == '\0' &&
           *number > 0 && *number <= INT_MAX;
}

int main(int argc, char **argv) {
    assert(argv);

    long count = 0;
    long iterations = 0;
    if (argc != 4 || (strcmp(argv[1], "poll") != 0 && strcmp(argv[1], "epoll") != 0) ||
        !parseNumber(argv[2], &count) || !parseNumber(argv[3], &iterations)) {
        fprintf(stderr, "Usage: %s <poll|epoll> <count> <iterations>\n", argv[0]);
        return EXIT_FAILURE;
    }

    return runBenchmark(strcmp(argv[1], "epoll") == 0, (size_t)count, iterations);
}
