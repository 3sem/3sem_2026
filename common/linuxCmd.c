#include "linuxCmd.h"

#include <unistd.h>
#include <assert.h>
#include <stdio.h>

const int COMMAND_NOT_FOUND_UNIX_CODE = 127;

int createPipe( int* fd)
{
    assert( fd);

    if( pipe(fd) == -1 )
    {
        perror( "pipe open failed\n");
        return 1;
    }

    return 0;
}

int dupFd2( int dst, int src)
{
    if ( dup2(dst, src) == -1 ) {
        perror( "dup2 failure");

        return 1;
    }
    return 0;
}

int execFromPipe( const char* fileName, char* const* args)
{
    execvp( fileName, args);
    perror( "no such command\n");
    _exit( COMMAND_NOT_FOUND_UNIX_CODE);
}

pid_t forkProc(void)
{
    pid_t pid = fork();
    if (pid < 0) {
       printf("Fork failed!\n");
    }
    return pid;
}

pid_t spawnCommandWithStdout(int cwdFd, char *const argv[], int *stdoutFd)
{
    int output[2];
    if (createPipe(output) != 0)
        return -1;

    pid_t pid = forkProc();
    if (pid == 0) {
        close(output[0]);
        if (fchdir(cwdFd) == -1) {
            perror("fchdir");
            _exit(126);
        }
        if (dupFd2(output[1], STDOUT_FILENO) != 0)
            _exit(126);
        if (output[1] != STDOUT_FILENO)
            close(output[1]);

        execFromPipe(argv[0], argv);
    }

    close(output[1]);
    if (pid < 0) {
        close(output[0]);
        return -1;
    }

    *stdoutFd = output[0];
    return pid;
}
