#include "monte_carlo.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int createShared(size_t mapped_size)
{
    struct timespec timestamp;
    if (clock_gettime(CLOCK_MONOTONIC, &timestamp) == -1) {
        perror("clock_gettime");
        return -1;
    }
    char name[32];
    snprintf(name, sizeof(name), "/mc4_%ld_%lx", (long)getpid(), (unsigned long)timestamp.tv_nsec);
    int shared_fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (shared_fd == -1) {
        perror("shm_open");
        return -1;
    }
    /* The descriptor survives unlink; no named object remains after this point. */
    if (shm_unlink(name) == -1) {
        perror("shm_unlink");
        close(shared_fd);
        return -1;
    }
    if (ftruncate(shared_fd, (off_t)mapped_size) == -1) {
        perror("ftruncate");
        close(shared_fd);
        return -1;
    }
    return shared_fd;
}

static void launchProducer(const char *program_path, int shared_fd)
{
    int flags = fcntl(shared_fd, F_GETFD);
    if (flags == -1 || fcntl(shared_fd, F_SETFD, flags & ~FD_CLOEXEC) == -1) {
        perror("fcntl shared descriptor");
        _Exit(EXIT_FAILURE);
    }
    char descriptor[32];
    snprintf(descriptor, sizeof(descriptor), "%d", shared_fd);
    const char *separator = strrchr(program_path, '/');
    if (separator == NULL) {
        execlp("program_a", "program_a", descriptor, (char *)NULL);
    } else {
        size_t prefix_size = (size_t)(separator - program_path) + 1;
        char *producer_path = malloc(prefix_size + sizeof("program_a"));
        if (producer_path == NULL) {
            perror("malloc");
            _Exit(EXIT_FAILURE);
        }
        memcpy(producer_path, program_path, prefix_size);
        memcpy(producer_path + prefix_size, "program_a", sizeof("program_a"));
        execl(producer_path, producer_path, descriptor, (char *)NULL);
        free(producer_path);
    }
    perror("exec program_a");
    _Exit(EXIT_FAILURE);
}

static int collectResults(const SharedData *shared, double started)
{
    uint64_t total_points = 0;
    uint64_t total_hits = 0;
    for (uint64_t index = 0; index < shared->threads; ++index) {
        const Result *result = &shared->results[index];
        if ((!shared->block_size && result->points != chunkSize(shared->points, shared->threads, index)) ||
            result->points > shared->points - total_points ||
            result->hits > result->points) {
            fprintf(stderr, "Invalid result in slot %" PRIu64 "\n", index);
            return EXIT_FAILURE;
        }
        total_points += result->points;
        total_hits += result->hits;
    }
    double total_seconds = monotonicTime() - started;
    if (total_points != shared->points || !isfinite(shared->worker_seconds) ||
        shared->worker_seconds <= 0) {
        fprintf(stderr, "Incomplete computation\n");
        return EXIT_FAILURE;
    }
    double estimate = (double)total_hits / (double)total_points;
    double exact = 1.0 / 3.0;
    double standard_error = sqrt(estimate * (1.0 - estimate) / (double)total_points);
    printf("{\"points\":%" PRIu64 ",\"threads\":%" PRIu64 ",\"seed\":%" PRIu64
           ",\"hits\":%" PRIu64 ",\"estimate\":%.17g,\"exact\":%.17g,"
           "\"absolute_error\":%.17g,\"standard_error\":%.17g,"
           "\"worker_seconds\":%.9f,\"total_seconds\":%.9f}\n",
           total_points, shared->threads, shared->seed, total_hits, estimate, exact,
           fabs(estimate - exact), standard_error, shared->worker_seconds, total_seconds);
    return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
    uint64_t points = 0;
    uint64_t threads = 0;
    uint64_t seed = 20261021;
    uint64_t block_size = 0;
    if (argc > 1 && strcmp(argv[argc - 1], "--dynamic") == 0) {
        block_size = BLOCK_POINTS;
        --argc;
    }
    if ((argc != 3 && argc != 4) || parseUnsigned(argv[1], &points) != 0 ||
        parseUnsigned(argv[2], &threads) != 0 ||
        (argc == 4 && parseUnsigned(argv[3], &seed) != 0) ||
        !validParameters(points, threads)) {
        fprintf(stderr, "Usage: %s N THREADS [SEED] [--dynamic]\n"
                "1 <= N <= %" PRIu64 "; 1 <= THREADS <= min(N, %u)\n",
                argv[0], UINT64_MAX / 2, MAX_THREADS);
        return EXIT_FAILURE;
    }
    size_t mapped_size = sharedSize(threads);
    int shared_fd = createShared(mapped_size);
    if (shared_fd == -1) {
        return EXIT_FAILURE;
    }
    SharedData *shared = mmap(NULL, mapped_size, PROT_READ | PROT_WRITE,
                              MAP_SHARED, shared_fd, 0);
    if (shared == MAP_FAILED) {
        perror("mmap");
        close(shared_fd);
        return EXIT_FAILURE;
    }
    *shared = (SharedData){.magic = SHARED_MAGIC, .points = points,
                          .threads = threads, .seed = seed, .block_size = block_size};
    double started = monotonicTime();
    pid_t child_pid = fork();
    if (child_pid == 0) {
        launchProducer(argv[0], shared_fd);
    }
    close(shared_fd);
    int status = EXIT_FAILURE;
    if (child_pid == -1) {
        perror("fork");
    } else {
        int child_status;
        pid_t waited;
        do {
            waited = waitpid(child_pid, &child_status, 0);
        } while (waited == -1 && errno == EINTR);
        if (waited == -1) {
            perror("waitpid");
        } else if (!WIFEXITED(child_status) || WEXITSTATUS(child_status) != 0) {
            fprintf(stderr, "program_a failed; partial results rejected\n");
        } else {
            status = collectResults(shared, started);
        }
    }
    if (munmap(shared, mapped_size) == -1) {
        perror("munmap");
        status = EXIT_FAILURE;
    }
    return status;
}
