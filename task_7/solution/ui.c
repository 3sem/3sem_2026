#include "ui.h"

#include "client/client.h"
#include "server/server.h"

#include <getopt.h>
#include <stddef.h>
#include <string.h>

static const struct option longOptions[] = {
    {"mode", required_argument, NULL, 'm'},
    {0, 0, NULL, 0}
};

static const ModeDescription_t modeDescriptions[] = {
    {"client", M_CLIENT, runClient},
    {"server", M_SERVER, runServer}
};

const ModeDescription_t* flagsHandle(int argc, char *argv[])
{
    const char *modeName = NULL;
    int opt;

    opterr = 0;
    while ((opt = getopt_long(argc, argv, "m:", longOptions, NULL)) != -1) {
        if (opt != 'm' || modeName != NULL)
            return NULL;

        modeName = optarg;
    }

    if (modeName == NULL || optind != argc)
        return NULL;

    for (size_t i = 0; i < sizeof(modeDescriptions) / sizeof(modeDescriptions[0]); ++i) {
        if (strcmp(modeName, modeDescriptions[i].name) == 0)
            return &modeDescriptions[i];
    }

    return NULL;
}
