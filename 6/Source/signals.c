#include "signals.h"

#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <sys/signalfd.h>

int initialize_signals() {
    int signal_fd;
    sigset_t read_signals;
    sigset_t block_signals;

    sigemptyset(&block_signals);
    sigaddset  (&block_signals, SIGINT );
    sigaddset  (&block_signals, SIGTERM);
    sigaddset  (&block_signals, SIGPIPE);
    sigaddset  (&block_signals, SIGHUP );
    sigaddset  (&block_signals, SIGQUIT);
    sigaddset  (&block_signals, SIGTSTP);

    sigemptyset(&read_signals);
    sigaddset  (&read_signals, SIGINT );
    sigaddset  (&read_signals, SIGTERM);


    if (sigprocmask (SIG_BLOCK, &block_signals, NULL) < 0){
        fprintf (stderr, "Signals block error: '%s'\n", strerror (errno));
        return -1;
    }

    if ((signal_fd = signalfd (-1, &read_signals, 0)) < 0){
        fprintf (stderr, "Couldn't setup signal FD: '%s'\n", strerror (errno));
        return -1;
    }

    return signal_fd;
}

void shutdown_signals(int signal_fd) {
    close (signal_fd);
}