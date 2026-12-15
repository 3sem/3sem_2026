#ifndef SERVER_EXECUTOR_H
#define SERVER_EXECUTOR_H

#include "frontend/serverResponse.h"

/* Borrows a complete line without LF. Returns 0 for both OK and ERR replies,
 * or -1 if the reply could not be prepared. The response must be idle. */
int executeRequest(char *line, ResponseState_t *response);

#endif /* SERVER_EXECUTOR_H */
