#ifndef CLIENT_INPUT_H
#define CLIENT_INPUT_H

#include "requestProtocol.h"

/* The returned argument points into line. */
ServerRequest getUserCommand(char *line, size_t capacity);

#endif /* CLIENT_INPUT_H */
