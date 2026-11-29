#include "monitor.h"
#include "ui.h"
#include "common/daemon/daemon.h"
#include "common/daemon/daemon-control.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]){
    bool daemonMode = false;
    const char *pidText;
    const char *command;
    MonitorContext context = {0};

    if (flagsHandle(argc, argv, &daemonMode, &pidText, &context.socketPath, &command) == -1) {
        fprintf(stderr, "Usage: %s [-i|--interactive|-d|--daemon] [--socket PATH] PID\n"
                        "       %s --socket PATH --control COMMAND\n", argv[0], argv[0]);
        return EXIT_FAILURE;
    }

    if (command != NULL)
        return sendDaemonCommand(context.socketPath, command) == 0 ? EXIT_SUCCESS : EXIT_FAILURE;

    if (parsePid(pidText, &context.targetPid) == -1) {
        fprintf(stderr, "Invalid PID: %s\n", pidText);
        return EXIT_FAILURE;
    }

    printf("Mode: %s, PID: %s\n",
           daemonMode ? "daemon" : "interactive", pidText);

    int result = daemonMode ? runDaemon(runMonitor, &context) : runMonitor(&context);
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
