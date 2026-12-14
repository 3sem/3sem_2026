#include "shm_ring.h"

static double get_elapsed_sec(struct timespec start, struct timespec end) {
    return (double)(end.tv_sec - start.tv_sec) +
           (double)(end.tv_nsec - start.tv_nsec) / 1e9;
}

static void run_consumer(ShmRingBuffer *ring, pid_t parent_pid,
                         const char *out_path) {
    int out_fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd == -1) {
        ring->transfer_aborted = 1;
        DIE("open output file");
    }

    sigset_t wait_mask;
    sigemptyset(&wait_mask);
    sigaddset(&wait_mask, SIG_DATA_READY);

    for (int i = 0; i < RING_SLOTS; ++i) {
        send_slot_signal(parent_pid, SIG_SLOT_FREE, i);
    }

    while (1) {
        int slot_idx = wait_slot_signal(&wait_mask, SIG_DATA_READY);
        if (slot_idx == EOF_MARKER) {
            break;
        }

        size_t bytes_to_write = ring->slots[slot_idx].data_len;
        size_t total_written = 0;

        while (total_written < bytes_to_write) {
            ssize_t written =
                write(out_fd, ring->slots[slot_idx].payload + total_written,
                      bytes_to_write - total_written);
            if (written == -1) {
                if (errno == EINTR) {
                    continue;
                }
                ring->transfer_aborted = 1;
                DIE("write output file");
            }
            total_written += (size_t)written;
        }

        send_slot_signal(parent_pid, SIG_SLOT_FREE, slot_idx);
    }

    if (close(out_fd) == -1) {
        DIE("close output file");
    }
}

static void run_producer(ShmRingBuffer *ring, pid_t child_pid,
                         const char *in_path) {
    int in_fd = open(in_path, O_RDONLY);
    if (in_fd == -1) {
        send_slot_signal(child_pid, SIG_DATA_READY, EOF_MARKER);
        DIE("open input file");
    }

    sigset_t wait_mask;
    sigemptyset(&wait_mask);
    sigaddset(&wait_mask, SIG_SLOT_FREE);

    bool eof = false;
    int in_flight = 0;

    while (!eof || in_flight > 0) {
        int free_slot = wait_slot_signal(&wait_mask, SIG_SLOT_FREE);

        if (eof) {
            in_flight--;
            continue;
        }

        if (in_flight > 0) {
            in_flight--;
        }

        size_t total_read = 0;
        while (total_read < CHUNK_BYTES) {
            ssize_t n = read(in_fd, ring->slots[free_slot].payload + total_read,
                             CHUNK_BYTES - total_read);
            if (n == -1) {
                if (errno == EINTR) {
                    continue;
                }
                DIE("read input file");
            }
            if (n == 0) {
                eof = true;
                break;
            }
            total_read += (size_t)n;
        }

        if (total_read > 0) {
            ring->slots[free_slot].data_len = total_read;
            send_slot_signal(child_pid, SIG_DATA_READY, free_slot);
            in_flight++;
        }
    }

    ring->eof_reached = 1;
    send_slot_signal(child_pid, SIG_DATA_READY, EOF_MARKER);

    if (close(in_fd) == -1) {
        DIE("close input file");
    }
}

int main(int argc, char *argv[]) {
    const char *in_path = (argc > 1) ? argv[1] : "input.txt";
    const char *out_path = (argc > 2) ? argv[2] : "output.txt";

    sigset_t orig_mask;
    block_rt_signals(&orig_mask);

    int shm_id = shmget(IPC_PRIVATE, sizeof(ShmRingBuffer), IPC_CREAT | 0600);
    if (shm_id == -1) {
        DIE("shmget");
    }

    ShmRingBuffer *ring = (ShmRingBuffer *)shmat(shm_id, NULL, 0);
    if (ring == (void *)-1) {
        shmctl(shm_id, IPC_RMID, NULL);
        DIE("shmat");
    }
    memset(ring, 0, sizeof(ShmRingBuffer));

    struct timespec t_start, t_end;
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    pid_t pid = fork();
    if (pid == -1) {
        shmdt(ring);
        shmctl(shm_id, IPC_RMID, NULL);
        DIE("fork");
    }

    if (pid == 0) {
        run_consumer(ring, getppid(), out_path);
        shmdt(ring);
        _exit(EXIT_SUCCESS);
    } else {
        run_producer(ring, pid, in_path);

        int status = 0;
        if (waitpid(pid, &status, 0) == -1) {
            DIE("waitpid");
        }

        clock_gettime(CLOCK_MONOTONIC, &t_end);

        shmdt(ring);
        if (shmctl(shm_id, IPC_RMID, NULL) == -1) {
            DIE("shmctl IPC_RMID");
        }

        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            fprintf(stderr, "Consumer exited abnormally\n");
            return EXIT_FAILURE;
        }

        printf("Transfer completed in %.6f sec\n",
               get_elapsed_sec(t_start, t_end));
    }

    return EXIT_SUCCESS;
}