#include "signalUtils.h"

#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

static int64_t monotonicMilliseconds(void) {
    struct timespec now = {0};
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        return -1;
    }

    return (int64_t)now.tv_sec * MILLISECONDS_PER_SECOND +
           now.tv_nsec / NANOSECONDS_PER_MILLISECOND;
}

errorCode_t blockTransferSignal(sigset_t *signalSet) {
    assert(signalSet);

    if (sigemptyset(signalSet) == -1) {
        return errSIGNAL_SET_INIT;
    }
    if (sigaddset(signalSet, SIGRTMIN) == -1) {
        return errSIGNAL_SET_ADD;
    }
    if (sigprocmask(SIG_BLOCK, signalSet, NULL) == -1) {
        return errSIGNAL_BLOCK;
    }

    return errSUCCESS;
}

errorCode_t sendTransferSignal(pid_t receiverPid, int word) {
    union sigval signalValue = {.sival_int = word};
    int64_t deadline = 0;

    for (;;) {
        if (sigqueue(receiverPid, SIGRTMIN, signalValue) == 0) {
            return errSUCCESS;
        }
        if (errno != EAGAIN && errno != EINTR) {
            return errSIGNAL_SEND;
        }

        int64_t now = monotonicMilliseconds();
        if (now == -1) {
            return errCLOCK;
        }
        if (deadline == 0) {
            deadline = now + SIGNAL_TIMEOUT_MS;
        }
        if (now >= deadline) {
            errno = ETIMEDOUT;
            return errTIMEOUT;
        }

        struct timespec delay = {.tv_nsec = SIGNAL_RETRY_NS};
        if (nanosleep(&delay, NULL) == -1 && errno != EINTR) {
            return errSLEEP;
        }
    }
}

errorCode_t waitTransferSignal(const sigset_t *signalSet, siginfo_t *signalInfo) {
    assert(signalSet);
    assert(signalInfo);

    int64_t startedAt = monotonicMilliseconds();
    if (startedAt == -1) {
        return errCLOCK;
    }
    int64_t deadline = startedAt + SIGNAL_TIMEOUT_MS;

    for (;;) {
        int64_t now = monotonicMilliseconds();
        if (now == -1) {
            return errCLOCK;
        }
        int64_t remaining = deadline - now;
        if (remaining <= 0) {
            errno = ETIMEDOUT;
            return errTIMEOUT;
        }

        struct timespec timeout = {
            .tv_sec = (time_t)(remaining / MILLISECONDS_PER_SECOND),
            .tv_nsec = (long)(remaining % MILLISECONDS_PER_SECOND) * NANOSECONDS_PER_MILLISECOND
        };
        if (sigtimedwait(signalSet, signalInfo, &timeout) != -1) {
            return errSUCCESS;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN) {
            errno = ETIMEDOUT;
            return errTIMEOUT;
        }
        return errSIGNAL_WAIT;
    }
}
