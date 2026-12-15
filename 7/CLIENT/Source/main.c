#include "FIFO.h"
#include "sys_v_queue.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <string.h>

#define MAX_PATH_SIZE 1024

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

int main (int argc, const char **argv) {
    ch_t *ch;
    buffer_t *buffer;
    char command[1024];
    char filename[1024];
    char dest[1024] = "./dest.txt";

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
    
    fprintf(stderr, "Register on server...\n");
    if (register_on_server(ch->rx_path, ch->tx_path)) return 1;
    fprintf(stderr, "Register successful!\n");

    printf("%s", help);
    while (1){
        if (scanf(" %s%*[' ']%[^\n]", command, filename) < 1) break;

        if (!strcmp(command, "e" )) break;
        if (!strcmp(command, "h" )) printf("%s", help);
        if (!strcmp(command, "i" )) printf(info, getpid(), dest);
        if (!strcmp(command, "sd")) strcpy(dest, filename);
        if (!strcmp(command, "gf")) {
            fprintf(stderr, "<%s>\n", filename);
            send_ser_cmd(ch, filename);
            get_ser_ans (ch, buffer, dest); 
        }
    }

    destroy_channel(ch);
    destroy_buffer (buffer);
}
