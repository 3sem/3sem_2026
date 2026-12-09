#include "helpers.h"

#include <ctype.h>

char *skipSpaces(char *text)
{
    while (isspace((unsigned char)*text))
        ++text;
    return text;
}

bool readTextLine(FILE *stream, char *line, size_t capacity)
{
    if (capacity == 0)
        return false;

    size_t length = 0;
    bool invalid = false;
    int byte;
    while ((byte = fgetc(stream)) != EOF && byte != '\n') {
        if (byte == '\0' || length == capacity - 1)
            invalid = true;
        else
            line[length++] = (char)byte;
    }

    line[length] = '\0';
    return !invalid && !ferror(stream) && (byte != EOF || length != 0);
}
