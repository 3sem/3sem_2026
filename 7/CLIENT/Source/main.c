#include "FIFO.h"
#include "sys_v_queue.h"
#include "signals.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/signalfd.h>



#define MAX_PATH_SIZE 1024

extern const char help[];
extern const char info[]; 

static void destroy_client(ch_t *ch, buffer_t *buffer, int signal_fd);

int main (int argc, const char **argv) {
    ch_t *ch;
    buffer_t *buffer;
    char command[1024];
    char filename[1024];
    char s_command[1048];
    char dest[1024] = "./dest.txt";
    
    int  signal_fd;

    char path[MAX_PATH_SIZE] = "/tmp/fifos/";

    mkdir(path, 0777);
    sprintf(path, "/tmp/fifos/%d/", getpid());
    mkdir(path, 0777);

    fprintf(stderr, "Create duplex ch...\n");
    if (!(ch = create_channel(path))) return 1;
    fprintf(stderr, "Duplex ch was created!\n");
    
    fprintf(stderr, "Create buffer...\n");
    if (!(buffer = create_buffer())) return 1;
    fprintf(stderr, "Destroy buffer!\n");

    fprintf(stderr, "stop signals...\n");
    if ((signal_fd = initialize_signals()) == -1) return 1;
    fprintf(stderr, "signals was stopped!\n");
    
    fprintf(stderr, "Register on server...\n");
    if (register_on_server(ch->rx_path, ch->tx_path)) return 1;
    fprintf(stderr, "Register successful!\n");

    int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);

    struct signalfd_siginfo sig_info;

    printf("%s", help);
    while (1){
        if (read(signal_fd, &sig_info, sizeof(sig_info)) == sizeof(sig_info)) {
            if (sig_info.ssi_signo == SIGTERM || sig_info.ssi_signo == SIGINT) {
                break;
            }
        }

        int res = fscanf(stdin, " %s%*[' ']%[^\n]", command, filename);
        if (res == EOF ){
            if (feof(stdin)) break;
            usleep(10000);
            continue;
        }
        if (res == 0) continue;

        if (!strcmp(command, "e" )) break;
        else if (!strcmp(command, "h" )) printf("%s", help);
        else if (!strcmp(command, "i" )) printf(info, getpid(), dest);
        else if (!strcmp(command, "sd")) {
            strcpy(dest, filename);
            filename[0] = '\0';
            fprintf(stderr, "dest file was switched\n");
        }
        else if (!strcmp(command, "gf")) {
            snprintf(s_command, 1048, "GET %s", filename);

            send_ser_cmd(ch, s_command);
            get_ser_ans (ch, buffer, dest); 
            filename[0]  = '\0';
            s_command[0] = '\0';
        }
        else fprintf(stderr, "no such command\n");
    }

    destroy_client(ch, buffer, signal_fd);
}

static void destroy_client(ch_t *ch, buffer_t *buffer, int signal_fd){
    shutdown_signals(signal_fd);
    send_ser_cmd(ch, "EXIT");
    destroy_channel(ch);
    destroy_buffer (buffer);

    fprintf(stderr, "CLIENT was destroyed\n");
    exit(0);
}

const char help[] = 
"COMMANDS:\n"
"\th  \t\thelp\n"
"\te  \t\texit\n"
"\ti  \t\tinfo\n"
"\tsd <name>\tswich destination file\n"
"\tgf <name>\tget file from server\n";

const char info[] = 
"CLIENT INFO:\n"
"\tpid \t:\t%d\n"
"\tdest\t:\t%s\n";
