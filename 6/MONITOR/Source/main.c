#include "sys_v_queue.h"
#include <stdlib.h>
#include <string.h>

#define MAX_COMMAND_SIZE 1024

char help_text[] = 
"COMMANDS:\n"
"\ti        :\t\tget info      \n"
"\tnp <num> :\t\tnew pid       \n"
"\tnt <num> :\t\tnew period    \n"
"\tl        :\t\tlast diff     \n"
"\thn <num> :\t\tn last diff   \n"
"\tf        :\t\tdestroy daemon\n"
"\th        :\t\thelp          \n"
"\te        :\t\texit          \n"
"\tbn <num> :\t\tundo n diffs  \n";

int main (int argc, const char **argv) {
    printf("Connect to daemon...\n");

    sys_v_queue_t *sys_v_queue = connect_sys_v_queue();
    if (!sys_v_queue) return 1;
    printf("Connection complite\n");

    char command_str [MAX_COMMAND_SIZE];
    char command_name[MAX_COMMAND_SIZE];

    command_t   *command   = malloc(sizeof(command_t  ));
    daemon_ans_t *daemon_ans = malloc(sizeof(daemon_ans_t));

    printf("%s", help_text);

    int is_work = 1;
    while (is_work){
        if (scanf(" %[^\n]", command_str) != 1){
            printf("exit");
            break;
        };

        sscanf(command_str, "%s", command_name);

        if (!strcmp(command_name, "e")){
            break;
        }
        else if (!strcmp(command_name, "h")){
            printf("%s", help_text);
            continue;
        }
        else if (!strcmp(command_name, "i")){
            command->mtype = CMD_GET_INFO;
        }
        else if (!strcmp(command_name, "l")){
            command->mtype = CMD_LAST;
        }
        else if (!strcmp(command_name, "f")){
            command->mtype = CMD_FINISH;
            is_work = 0;
        }
        else if (!strcmp(command_name, "np")){
            if (sscanf(command_str, "%*s %d", &command->num) != 1){
                printf("command err\n");
                continue;
            }
            command->mtype = CMD_NEW_PID;
        }
        else if (!strcmp(command_name, "nt")){
            if (sscanf(command_str, "%*s %d", &command->num) != 1){
                printf("command err\n");
                continue;
            }
            command->mtype = CMD_NEW_PERIOD;
        }
        else if (!strcmp(command_name, "hn")){
            if (sscanf(command_str, "%*s %d", &command->num) != 1){
                printf("command err\n");
                continue;
            }
            command->mtype = CMD_HIST;
        }
        else if (!strcmp(command_name, "bn")){
            if (sscanf(command_str, "%*s %d", &command->num) != 1){
                printf("command err\n");
                continue;
            }
            command->mtype = CMD_BACK;
        }
        else {
            printf("no such command\n");
            continue;
        }

        sys_v_queue->sys_v_queue_ops.send_command(sys_v_queue, command  );
        sys_v_queue->sys_v_queue_ops.get_ans     (sys_v_queue, daemon_ans);
    }

    exit_sys_v_queue(sys_v_queue);
    printf("Connection Destroyed\n");

    free(daemon_ans);
    free(command);

    return 0;
}