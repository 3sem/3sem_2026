#include "serverExecutor.h"

#include "backend/serverHandler.h"
#include "requestProtocol.h"

int executeRequest(char *line, ResponseState_t *response)
{
    ServerRequest request;
    ServerReplyCode status = parseRequest(line, &request);
    if (status != REPLY_OK)
        return prepareResponse(response, (ServerReply){ .code = status }, -1);

    CommandResult_t result = handleRequest(request);
    return prepareResponse(response, result.reply, result.fileFd);
}
