#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#define MAX_COMMANDS 32

/*
 * Разбивает строку по пробелам на аргументы. Массив растёт по мере надобности.
 */
static char **split_words(char *text)
{
    size_t capacity = 16;
    size_t count = 0;
    char *save = NULL;
    char **words = malloc(capacity * sizeof(*words));

    if (words == NULL)
        return NULL;

    for (char *word = strtok_r(text, " \t\n", &save);
         word != NULL;
         word = strtok_r(NULL, " \t\n", &save)) {
        if (count + 1 >= capacity) {
            capacity *= 2;
            char **bigger = realloc(words, capacity * sizeof(*bigger));
            if (bigger == NULL) {
                free(words);
                return NULL;
            }
            words = bigger;
        }
        words[count++] = word;
    }
    words[count] = NULL;
    return words;
}

/*
 * Запускает одну строку: разбивает её по '|' на команды, каждую — по
 * пробелам на аргументы, и выполняет конвейер через fork/execvp.
 * Возвращает код последнего процесса.
 */
static int run_line(char *line)
{
    char *commands[MAX_COMMANDS];
    int command_count = 0;
    char *save = NULL;

    for (char *part = strtok_r(line, "|", &save);
         part != NULL && command_count < MAX_COMMANDS;
         part = strtok_r(NULL, "|", &save))
        commands[command_count++] = part;

    pid_t pids[MAX_COMMANDS];
    int started = 0;
    int previous_read = -1;

    for (int i = 0; i < command_count; ++i) {
        char **args = split_words(commands[i]);
        if (args == NULL) {
            perror("malloc");
            if (previous_read != -1)
                close(previous_read);
            return 1;
        }

        if (args[0] == NULL) {
            free(args);
            continue;
        }

        int channel[2] = {-1, -1};
        int need_pipe = (i + 1 < command_count);
        if (need_pipe && pipe(channel) == -1) {
            perror("pipe");
            free(args);
            if (previous_read != -1)
                close(previous_read);
            return 1;
        }

        pid_t pid = fork();
        if (pid == -1) {
            perror("fork");
            if (need_pipe) {
                close(channel[0]);
                close(channel[1]);
            }
            free(args);
            if (previous_read != -1)
                close(previous_read);
            return 1;
        }

        if (pid == 0) {
            if (previous_read != -1) {
                dup2(previous_read, STDIN_FILENO);
                close(previous_read);
            }
            if (need_pipe) {
                close(channel[0]);
                dup2(channel[1], STDOUT_FILENO);
                close(channel[1]);
            }
            execvp(args[0], args);
            perror(args[0]);
            _exit(127);
        }

        free(args);
        pids[started++] = pid;
        if (previous_read != -1)
            close(previous_read);
        if (need_pipe) {
            close(channel[1]);
            previous_read = channel[0];
        } else {
            previous_read = -1;
        }
    }

    if (previous_read != -1)
        close(previous_read);

    int last_status = 0;
    for (int i = 0; i < started; ++i) {
        int status;
        if (waitpid(pids[i], &status, 0) == -1) {
            perror("waitpid");
            last_status = 1;
        } else if (WIFEXITED(status)) {
            last_status = WEXITSTATUS(status);
            printf("process %d: exit code %d\n", i + 1, last_status);
        } else if (WIFSIGNALED(status)) {
            last_status = 128 + WTERMSIG(status);
            printf("process %d: killed by signal %d\n",
                   i + 1, WTERMSIG(status));
        }
    }
    return last_status;
}

int main(void)
{
    char *line = NULL;
    size_t capacity = 0;
    int interactive = isatty(STDIN_FILENO);
    int last = 0;

    for (;;) {
        if (interactive) {
            printf("> ");
            fflush(stdout);
        }
        if (getline(&line, &capacity, stdin) == -1)
            break;
        last = run_line(line);
    }

    free(line);
    return last;
}