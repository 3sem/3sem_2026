#include "ui.h"

#include <assert.h>
#include <errno.h>
#include <getopt.h>
#include <limits.h>
#include <stdlib.h>

static const struct option longOptions[] = {
    {"daemon",      no_argument, NULL, 'd'},
    {"interactive", no_argument, NULL, 'i'},
    {"socket",      required_argument, NULL, 's'},
    {"control",     required_argument, NULL, 'c'},
    {0, 0, NULL, 0}
};

int flagsHandle(int argc, char *argv[], bool *daemonMode,
                const char **pidText, const char **socketPath, const char **command)
{
    assert(argv);
    assert(daemonMode);
    assert(pidText);
    assert(socketPath);
    assert(command);

    int selectedMode = 0;
    *socketPath = NULL;
    *command = NULL;
    int opt;

    opterr = 0;
    while ((opt = getopt_long(argc, argv, "id", longOptions, NULL)) != -1) {
        if (opt == 's') {
            if (*socketPath != NULL)
                return -1;
            *socketPath = optarg;
            continue;
        }
        if (opt == 'c') {
            if (*command != NULL)
                return -1;
            *command = optarg;
            continue;
        }

        if (opt == '?' || selectedMode != 0)
            return -1;

        selectedMode = opt;
    }

    if (*command != NULL) {
        if (selectedMode != 0 || *socketPath == NULL || argc != optind)
            return -1;
        *daemonMode = false;
        *pidText = NULL;
        return 0;
    }

    if (argc - optind != 1)
        return -1;

    *daemonMode = selectedMode == 'd';
    *pidText = argv[optind];
    return 0;
}

int parsePid(const char *text, pid_t *pid)
{
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);

    if (errno == ERANGE || *end != '\0' || value <= 0 || value > INT_MAX)
        return -1;

    *pid = (pid_t)value;
    return 0;
}
