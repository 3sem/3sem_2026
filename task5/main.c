#include "common.h"
#include "shared_memory.h"

static double get_time_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(void) {
    sigset_t block_set;
    sigemptyset(&block_set);
    sigaddset(&block_set, SIG_DATA_READY);
    sigaddset(&block_set, SIG_BUFFER_FREE);
    CHECK(sigprocmask(SIG_BLOCK, &block_set, NULL) == -1, "sigprocmask");

    int shm_id = shmget(IPC_PRIVATE, sizeof(SharedData), IPC_CREAT | 0666);
    CHECK(shm_id == -1, "shmget");

    SharedData *shm = (SharedData *)shmat(shm_id, NULL, 0);
    CHECK(shm == (void *)-1, "shmat producer");
    shm->eof = 0;
    shm->size = 0;

    pid_t parent_pid = getpid();
    pid_t child_pid = fork();
    CHECK(child_pid == -1, "fork");

    if (child_pid == 0) {
        shmdt(shm);
        run_consumer(shm_id, parent_pid);
        exit(EXIT_SUCCESS);
    }

    FILE *in = fopen("input.txt", "rb");
    CHECK(!in, "fopen input.txt");

    double start_time = get_time_sec();

    while (1) {
        size_t bytes_read = fread(shm->buffer, 1, BUFFER_SIZE, in);
        if (bytes_read > 0) {
            shm->size = bytes_read;
            notify_and_wait(child_pid, SIG_DATA_READY, SIG_BUFFER_FREE);
        }

        if (bytes_read < BUFFER_SIZE) {
            if (ferror(in)) {
                perror("fread input.txt");
                exit(EXIT_FAILURE);
            }
            break;
        }
    }
    shm->eof = 1;
    CHECK(kill(child_pid, SIG_DATA_READY) == -1, "kill EOF");

    waitpid(child_pid, NULL, 0);
    double elapsed = get_time_sec() - start_time;

    printf("Время выполнения: %.6f сек\n", elapsed);

    fclose(in);
    shmdt(shm);
    shmctl(shm_id, IPC_RMID, NULL);

    return 0;
}
