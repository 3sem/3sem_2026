#include "requestProtocol.h"

const CommandDescription commandTable[] = {
    {"GET", COM_GET, true}
};

const size_t commandCount = sizeof(commandTable) / sizeof(commandTable[0]);
