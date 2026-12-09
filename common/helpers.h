#ifndef COMMON_HELPERS_H
#define COMMON_HELPERS_H

#include <stdbool.h>
#include <stdio.h>

char *skipSpaces(char *text);

/* Read one line without its newline. Consume invalid lines in full. */
bool readTextLine(FILE *stream, char *line, size_t capacity);

#endif /* COMMON_HELPERS_H */
