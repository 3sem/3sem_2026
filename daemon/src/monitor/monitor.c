#define _GNU_SOURCE

#include "monitor/monitor.h"
#include "monitor/daemonize.h"
#include "monitor/monitor_control.h"
#include "monitor/monitor_history.h"
#include "monitor/monitor_report.h"
#include "monitor/monitor_timer.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/signalfd.h>
#include <unistd.h>

struct monitor_session {
    struct monitor_history* history;
    long period_ms;
    struct timespec deadline;
    bool failed;
};

enum timer_event {
    TIMER_TICK,
    TIMER_STOP,
    TIMER_ERROR,
};

static bool set_next_deadline(struct monitor_session* session,
                              long period_ms) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("Could not read the monitor clock");
        return false;
    }
    session->period_ms = period_ms;
    session->deadline = add_timer_period(now, period_ms);
    return true;
}

static bool handle_monitor_command(const struct monitor_command* command,
                                   FILE* reply,
                                   void* context) {
    struct monitor_session* session = context;
    if (session->failed) {
        fputs("The monitor is stopping after a history error\n", reply);
        return false;
    }
    switch (command->kind) {
    case MONITOR_COMMAND_PERIOD:
        if (!set_next_deadline(session, command->value)) {
            fputs("Could not update the sampling period\n", reply);
            return false;
        }
        return fprintf(reply, "period %ld\n", session->period_ms) >= 0;
    case MONITOR_COMMAND_PID: {
        enum monitor_pid_result result = change_monitor_pid(session->history, command->value);
        if (result == MONITOR_PID_FATAL || (result == MONITOR_PID_CHANGED && !set_next_deadline(session, session->period_ms)))
            session->failed = true;

        if (result == MONITOR_PID_ERROR || session->failed) {
            fprintf(reply, "Could not switch to PID %ld\n", command->value);
            return false;
        }
        return fprintf(reply, "pid %ld\n", current_monitor_history(session->history).pid) >= 0;
    }
    case MONITOR_COMMAND_DIFF:
        if (!show_recent_samples(current_monitor_history(session->history), (uintmax_t)command->value, reply)) {
            fputs("Could not read the requested samples\n", reply);
            return false;
        }
        return true;
    }
    return false;
}

static enum timer_event wait_for_tick(struct monitor_session* session,
                                      struct monitor_control* control,
                                      int signal_fd) {
    struct pollfd descriptors[] = {
        {.fd = signal_fd, .events = POLLIN},
        {.fd = control->fifo_fd, .events = POLLIN},
    };
    while (true) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Could not read the monitor clock");
            return TIMER_ERROR;
        }
        int timeout = monitor_poll_timeout(now, session->deadline);
        int ready = poll(descriptors, sizeof(descriptors) / sizeof(descriptors[0]), timeout);
        if (ready == -1) {
            if (errno == EINTR)
                continue;
            perror("Could not wait for a monitor event");
            return TIMER_ERROR;
        }

        if (descriptors[0].revents & POLLIN) {
            struct signalfd_siginfo signal_info;
            if (read(signal_fd, &signal_info, sizeof(signal_info)) == (ssize_t)sizeof(signal_info))
                return TIMER_STOP;
            if (errno == EINTR || errno == EAGAIN)
                continue;
            perror("Could not read the monitor stop signal");
            return TIMER_ERROR;
        }
        if ((descriptors[0].revents | descriptors[1].revents) & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "A monitor event descriptor failed\n");
            return TIMER_ERROR;
        }
        if (ready == 0 || timeout == 0)
            return TIMER_TICK;
        if (descriptors[1].revents & POLLIN) {
            if (!read_monitor_control(control, handle_monitor_command, session) || session->failed)
                return TIMER_ERROR;
        }
    }
}

static bool monitor_loop(struct monitor_session* session,
                         struct monitor_control* control,
                         int signal_fd) {
    while (true) {
        enum timer_event event = wait_for_tick(session, control, signal_fd);
        if (event != TIMER_TICK)
            return event == TIMER_STOP;
        if (!record_monitor_sample(session->history))
            return false;

        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Could not read the monitor clock");
            return false;
        }
        do {
            session->deadline = add_timer_period(session->deadline, session->period_ms);
        } while (monitor_time_before(session->deadline, now));
    }
}

static bool monitor_directory(long pid,
                              const char* directory,
                              long period_ms,
                              long max_snapshots,
                              const sigset_t* signals,
                              int* startup_fd) {
    struct monitor_history* history = open_monitor_history(directory, pid, max_snapshots);
    if (history == NULL)
        return false;

    struct monitor_session session = {
        .history = history,
        .period_ms = period_ms,
    };
    bool success = false;
    bool configured = true;
    char* daemon_pid = NULL;
    if (configured && *startup_fd != -1) {
        if (redirect_daemon_streams(directory))
            daemon_pid = publish_daemon_pid(directory);
        configured = daemon_pid != NULL;
    }

    if (configured) {
        int signal_fd = signalfd(-1, signals, SFD_NONBLOCK | SFD_CLOEXEC);
        if (signal_fd == -1) {
            perror("Could not create the monitor signal descriptor");
        } else {
            struct monitor_control control;
            if (open_monitor_control(&control, directory)) {
                if (set_next_deadline(&session, period_ms) && notify_monitor_ready(startup_fd))
                    success = monitor_loop(&session, &control, signal_fd);
                if (!close_monitor_control(&control))
                    success = false;
            }
            close(signal_fd);
        }
    }

    if (!close_monitor_history(history))
        success = false;
    if (daemon_pid != NULL) {
        if (unlink(daemon_pid) == -1) {
            perror(daemon_pid);
            success = false;
        }
        free(daemon_pid);
    }
    return success;
}

static bool run_monitor_with_status(long pid,
                                    const char* history_directory,
                                    long period_ms,
                                    long max_snapshots,
                                    int startup_fd) {
    sigset_t signals;
    sigset_t previous_signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, &previous_signals) == -1) {
        perror("Could not block monitor stop signals");
        if (startup_fd != -1)
            close(startup_fd);
        return false;
    }

    bool success = monitor_directory(pid, history_directory, period_ms, max_snapshots, &signals, &startup_fd);
    if (startup_fd != -1)
        close(startup_fd);
    if (sigprocmask(SIG_SETMASK, &previous_signals, NULL) == -1) {
        perror("Could not restore the signal mask");
        return false;
    }
    return success;
}

bool run_monitor(long pid,
                 const char* history_directory,
                 long period_ms,
                 long max_snapshots) {
    return run_monitor_with_status(pid, history_directory, period_ms, max_snapshots, -1);
}

bool run_monitor_detached(long pid,
                          const char* history_directory,
                          long period_ms,
                          long max_snapshots,
                          int startup_fd) {
    return run_monitor_with_status(pid, history_directory, period_ms, max_snapshots, startup_fd);
}
