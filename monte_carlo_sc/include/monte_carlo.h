#ifndef MONTE_CARLO_H
#define MONTE_CARLO_H

#include <stdbool.h>
#include <stdint.h>

bool parse_uint64(const char* text,
                  uint64_t* value);
uint64_t count_hits(uint64_t points,
                    uint32_t seed);

#endif
