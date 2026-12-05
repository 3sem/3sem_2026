#include "common.h"
#include "shared_memory.h"

void notify_and_wait(pid_t target_pid, int send_sig, int wait_sig) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, wait_sig);

    CHECK(kill(target_pid, send_sig) == -1, "kill");

    int sig;
    while (sigwait(&set, &sig) != 0) {
        if (errno != EINTR) {
            perror("sigwait");
            exit(EXIT_FAILURE);
        }
    }
}

void run_consumer(int shm_id, pid_t parent_pid) {
    SharedData *shm = (SharedData *)shmat(shm_id, NULL, 0);
    CHECK(shm == (void *)-1, "shmat consumer");

    FILE *out = fopen("output.txt", "wb");
    CHECK(!out, "fopen output.txt");

    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIG_DATA_READY);

    int sig;
    while (1) {
        while (sigwait(&set, &sig) != 0) {
            if (errno != EINTR) {
                perror("sigwait consumer");
                exit(EXIT_FAILURE);
            }
        }

        if (shm->eof) {
            break; 
        }

        if (shm->size > 0) {
            size_t written = fwrite(shm->buffer, 1, shm->size, out);
            CHECK(written != shm->size, "fwrite output.txt");
        }

        CHECK(kill(parent_pid, SIG_BUFFER_FREE) == -1, "kill consumer");
    }

    fflush(out);
    fclose(out);
    shmdt(shm);
}

