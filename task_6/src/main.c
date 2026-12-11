#include "monitor.h"

#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void Usage(const char* name)
{
    fprintf(stderr,
            "usage:\n"
            "  %s [-i] [-t MS] PID     interactive mode\n"
            "  %s -d [-t MS] PID       daemon mode\n"
            "  %s -c \"COMMAND\"         send a command to the daemon\n"
            "  -w DIR                  watch DIR instead of /proc/PID/cwd\n",
            name, name, name);
}

static int Daemonize(const char* log_path)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid > 0)
        exit(0);

    setsid();
    signal(SIGHUP, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    pid = fork();
    if (pid < 0)
        return -1;
    if (pid > 0) {
        printf("daemon started, pid %d\n", pid);
        exit(0);
    }

    umask(077);
    if (chdir("/") < 0)
        return -1;

    int null_fd = open("/dev/null", O_RDWR);
    int log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    dup2(null_fd, STDIN_FILENO);
    dup2(log_fd >= 0 ? log_fd : null_fd, STDOUT_FILENO);
    dup2(log_fd >= 0 ? log_fd : null_fd, STDERR_FILENO);
    if (null_fd > STDERR_FILENO)
        close(null_fd);
    if (log_fd > STDERR_FILENO)
        close(log_fd);
    return 0;
}

int main(int argc, char* argv[])
{
    Monitor m;
    memset(&m, 0, sizeof(m));
    m.period_ms = 1000;
    m.interactive = 1;

    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd)))
        return 1;
    snprintf(m.data_dir, sizeof(m.data_dir), "%s/fsmon_data", cwd);

    const char* command = NULL;
    const char* watch_dir = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "dic:t:w:")) != -1) {
        switch (opt) {
        case 'd': m.interactive = 0; break;
        case 'i': m.interactive = 1; break;
        case 'c': command = optarg; break;
        case 't': m.period_ms = atoi(optarg); break;
        case 'w': watch_dir = optarg; break;
        default: Usage(argv[0]); return 1;
        }
    }

    if (command)
        return SendCommand(m.data_dir, command);

    if (optind >= argc || m.period_ms < 10) {
        Usage(argv[0]);
        return 1;
    }

    int pid = atoi(argv[optind]);
    char dir[PATH_MAX];
    if (watch_dir) {
        if (!realpath(watch_dir, dir)) {
            perror(watch_dir);
            return 1;
        }
    } else if (GetProcessDir(pid, dir) < 0) {
        fprintf(stderr, "cannot read /proc/%d/cwd\n", pid);
        return 1;
    }

    mkdir(m.data_dir, 0700);
    if (MonitorStart(&m, pid, dir) < 0)
        return 1;

    if (!m.interactive) {
        char log_path[PATH_MAX];
        snprintf(log_path, sizeof(log_path), "%s/fsmon.log", m.data_dir);
        fflush(stdout);
        if (Daemonize(log_path) < 0) {
            perror("fork");
            return 1;
        }
    }

    MonitorRun(&m);
    MonitorStop(&m);
    return 0;
}
