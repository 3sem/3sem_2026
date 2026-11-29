#include "monitor.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]){
    bool daemonMode = false;
    const char *pidText;

    if (flagsHandle(argc, argv, &daemonMode, &pidText) == -1) {
        fprintf(stderr, "Usage: %s [-i|--interactive|-d|--daemon] PID\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    pid_t targetPid = 0;
    if (parsePid(pidText, &targetPid) == -1) {
        fprintf(stderr, "Invalid PID: %s\n", pidText);
        return EXIT_FAILURE;
    }

    printf("Mode: %s, PID: %s\n",
           daemonMode ? "daemon" : "interactive", pidText);

    if(daemonMode){
        printf("not implemented yet\n");
    }
    else{
        return runMonitor(&targetPid) == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
