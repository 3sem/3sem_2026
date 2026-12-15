#ifndef CLIENT_INPUT_H
#define CLIENT_INPUT_H

#include "requestProtocol.h"

ServerRequest getUserCommand(char *line, size_t capacity);

#endif
