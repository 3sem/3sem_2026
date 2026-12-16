#define _DEFAULT_SOURCE

#include "monte_carlo.h"

#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>

bool parse_uint64(const char* text,
                  uint64_t* value) {
    if (text == NULL || *text == '\0')
        return false;
    for (const char* digit = text; *digit != '\0'; ++digit)
        if (*digit < '0' || *digit > '9')
            return false;

    errno = 0;
    const uintmax_t parsed = strtoumax(text, NULL, 10);
    if (errno == ERANGE || parsed > UINT64_MAX)
        return false;
    *value = (uint64_t)parsed;
    return true;
}

uint64_t count_hits(uint64_t points,
                    uint32_t seed) {
    struct drand48_data random_state = {0};
    unsigned short seed_words[] = {
        0x330e,
        (unsigned short)(seed & 0xffffu),
        (unsigned short)(seed >> 16),
    };
    seed48_r(seed_words, &random_state);

    uint64_t hits = 0;
    for (uint64_t i = 0; i < points; ++i) {
        double x;
        double y;
        drand48_r(&random_state, &x);
        drand48_r(&random_state, &y);
        if (y <= x)
            ++hits;
    }
    return hits;
}
