#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>

#define UDP_PORT 8123
#define DEFAULT_TCP_PORT 8125
#define MAXLINE 4096

int server_cores = 1;
int tcp_port = DEFAULT_TCP_PORT;

typedef struct {
    double a;
    double b;
    long long points;
    long long hits;
    unsigned int seed;
} mc_task_t;

void* handler(void* args);
void* udp_discovery_listener(void* args);
void* mc_compute_thread(void* args);

// Подынтегральная функция f(x) = x^2 (на [0, 1] интеграл = 1/3)
double func(double x) {
    return x * x;
}

int main(int argc, char* argv[]) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    server_cores = (n > 0) ? (int)n : 1;

    // Необязательные аргументы для локального тестирования: ./server <cores> <tcp_port>
    if (argc >= 2) server_cores = atoi(argv[1]);
    if (argc >= 3) tcp_port = atoi(argv[2]);

    // 1. Запуск UDP-потока обнаружения
    pthread_t udp_tid;
    if (pthread_create(&udp_tid, NULL, udp_discovery_listener, NULL) != 0) {
        perror("pthread_create udp");
        return 1;
    }
    pthread_detach(udp_tid);

    // 2. Запуск основного TCP-сервера
    int sockfd;
    struct sockaddr_in servaddr, cliaddr;

    if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    memset(&servaddr, 0, sizeof(servaddr));
    memset(&cliaddr, 0, sizeof(cliaddr));

    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    servaddr.sin_port = htons(tcp_port);

    if (bind(sockfd, (struct sockaddr*)&servaddr, sizeof(servaddr)) == -1) {
        perror("bind");
        return 1;
    }

    if (listen(sockfd, 16) == -1) {
        perror("listen");
        return 1;
    }

    printf("[TCP] Server listening on port %d (cores: %d)\n", tcp_port, server_cores);
    socklen_t len = sizeof(cliaddr);
    unsigned conn_cnt = 0;

    while (conn_cnt < 10000) {
        int connfd = accept(sockfd, (struct sockaddr*)&cliaddr, &len);
        if (connfd < 0) {
            perror("accept");
            continue;
        }
        conn_cnt++;
        printf("[TCP] Accepted connection from %s\n", inet_ntoa(cliaddr.sin_addr));

        int* pconn = malloc(sizeof(int));
        *pconn = connfd;
        pthread_t tid;
        pthread_create(&tid, NULL, handler, (void*)pconn);
        pthread_detach(tid);
    }

    close(sockfd);
    return 0;
}

// UDP-слушатель (отвечает на широковещательные запросы клиента)
void* udp_discovery_listener(void* args) {
    (void)args;
    int sockfd;
    char buffer[MAXLINE];
    struct sockaddr_in servaddr, cliaddr;

    if ((sockfd = socket(AF_INET, SOCK_DGRAM, 0)) == -1) {
        perror("udp socket");
        return NULL;
    }

    int opt = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#ifdef SO_REUSEPORT
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
#endif

    memset(&servaddr, 0, sizeof(servaddr));
    memset(&cliaddr, 0, sizeof(cliaddr));

    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = INADDR_ANY;
    servaddr.sin_port = htons(UDP_PORT);

    if (bind(sockfd, (const struct sockaddr*)&servaddr, sizeof(servaddr)) == -1) {
        perror("udp bind");
        close(sockfd);
        return NULL;
    }

    printf("[UDP] Discovery listening on port %d\n", UDP_PORT);

    while (1) {
        socklen_t len = sizeof(cliaddr);
        int input_len = recvfrom(sockfd, (char*)buffer, MAXLINE - 1, 0,
                                 (struct sockaddr*)&cliaddr, &len);
        if (input_len <= 0) continue;

        buffer[input_len] = '\0';
        if (strncmp(buffer, "DISCOVER", 8) == 0) {
            char back[MAXLINE];
            snprintf(back, sizeof(back), "READY %d %d\n", server_cores, tcp_port);
            sendto(sockfd, back, strlen(back), MSG_CONFIRM,
                   (const struct sockaddr*)&cliaddr, len);
            printf("[UDP] Replied to %s -> %s", inet_ntoa(cliaddr.sin_addr), back);
        }
    }

    close(sockfd);
    return NULL;
}

// Рабочий поток вычисления Монте-Карло
void* mc_compute_thread(void* args) {
    mc_task_t* t = (mc_task_t*)args;
    long long local_hits = 0;
    double width = t->b - t->a;
    double y_max = 1.0;

    for (long long i = 0; i < t->points; i++) {
        double x = t->a + ((double)rand_r(&t->seed) / RAND_MAX) * width;
        double y = ((double)rand_r(&t->seed) / RAND_MAX) * y_max;
        if (y <= func(x)) {
            local_hits++;
        }
    }
    t->hits = local_hits;
    return NULL;
}

// Обработчик TCP-соединения
void* handler(void* argv) {
    int connection = *((int*)argv);
    free(argv);

    char buf[MAXLINE];
    memset(buf, 0, MAXLINE);

    int len = read(connection, buf, MAXLINE - 1);
    if (len <= 0) {
        if (len == -1) perror("read");
        close(connection);
        return NULL;
    }
    buf[len] = '\0';

    double a, b;
    long long points;
    if (sscanf(buf, "TASK %lf %lf %lld", &a, &b, &points) == 3) {
        printf("[TCP %d] Computing [%.3f, %.3f], points = %lld on %d threads...\n",
               connection, a, b, points, server_cores);

        pthread_t* threads = malloc(sizeof(pthread_t) * server_cores);
        mc_task_t* tasks = malloc(sizeof(mc_task_t) * server_cores);

        long long base = points / server_cores;
        long long rem = points % server_cores;

        for (int i = 0; i < server_cores; i++) {
            tasks[i].a = a;
            tasks[i].b = b;
            tasks[i].points = base + (i == server_cores - 1 ? rem : 0);
            tasks[i].hits = 0;
            tasks[i].seed = (unsigned int)(time(NULL) ^ (i * 7919) ^ connection);
            pthread_create(&threads[i], NULL, mc_compute_thread, &tasks[i]);
        }

        long long total_hits = 0;
        for (int i = 0; i < server_cores; i++) {
            pthread_join(threads[i], NULL);
            total_hits += tasks[i].hits;
        }

        free(threads);
        free(tasks);

        snprintf(buf, sizeof(buf), "RESULT %lld %lld\n", total_hits, points);
        write(connection, buf, strlen(buf));
        printf("[TCP %d] Sent result: %s", connection, buf);
    }

    close(connection);
    return NULL;
}
