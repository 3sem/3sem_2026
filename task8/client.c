#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>

#define UDP_PORT 8123
#define MAXLINE 4096
#define MAX_SERVERS 64

typedef struct {
    struct in_addr addr;
    int port;
    int cores;
    double a;
    double b;
    long long points;
    long long hits;
} ServerNode;

void* handler_client(void* arg);

// Отправка UDP Broadcast по всем активным интерфейсам и сбор ответов
int discover_servers(ServerNode* list, int max_count, const char* custom_bcast) {
    int sockfd;
    char buffer[MAXLINE];
    struct sockaddr_in servaddr, cliaddr;
    const char* hello_msg = "DISCOVER\n";

    if ((sockfd = socket(AF_INET, SOCK_DGRAM, 0)) == -1) {
        perror("udp socket");
        return -1;
    }

    int broadcast = 1;
    if (setsockopt(sockfd, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast)) == -1) {
        perror("setsockopt SO_BROADCAST");
        close(sockfd);
        return -1;
    }

    struct timeval tv;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_port = htons(UDP_PORT);

    if (custom_bcast != NULL) {
        servaddr.sin_addr.s_addr = inet_addr(custom_bcast);
        sendto(sockfd, hello_msg, strlen(hello_msg), MSG_CONFIRM,
               (const struct sockaddr*)&servaddr, sizeof(servaddr));
    } else {
        // Автоматическая рассылка на broadcast-адреса всех интерфейсов + loopback
        struct ifaddrs *ifap, *ifa;
        if (getifaddrs(&ifap) == 0) {
            for (ifa = ifap; ifa != NULL; ifa = ifa->ifa_next) {
                if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
                if (!(ifa->ifa_flags & IFF_UP)) continue;

                if (ifa->ifa_flags & IFF_LOOPBACK) {
                    servaddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                } else if (ifa->ifa_flags & IFF_BROADCAST && ifa->ifa_broadaddr) {
                    servaddr.sin_addr = ((struct sockaddr_in*)ifa->ifa_broadaddr)->sin_addr;
                } else {
                    continue;
                }
                sendto(sockfd, hello_msg, strlen(hello_msg), MSG_CONFIRM,
                       (const struct sockaddr*)&servaddr, sizeof(servaddr));
            }
            freeifaddrs(ifap);
        }
        // Дополнительно шлём на глобальный broadcast
        servaddr.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        sendto(sockfd, hello_msg, strlen(hello_msg), MSG_CONFIRM,
               (const struct sockaddr*)&servaddr, sizeof(servaddr));
    }

    int count = 0;
    while (count < max_count) {
        socklen_t size_saddr = sizeof(cliaddr);
        int len = recvfrom(sockfd, buffer, MAXLINE - 1, 0,
                           (struct sockaddr*)&cliaddr, &size_saddr);
        if (len < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            perror("recvfrom");
            break;
        }

        buffer[len] = '\0';
        int cores = 0, tcp_port = 0;
        if (sscanf(buffer, "READY %d %d", &cores, &tcp_port) == 2 && cores > 0) {
            int exists = 0;
            for (int i = 0; i < count; i++) {
                if (list[i].addr.s_addr == cliaddr.sin_addr.s_addr && list[i].port == tcp_port) {
                    exists = 1;
                    break;
                }
            }
            if (!exists) {
                list[count].addr = cliaddr.sin_addr;
                list[count].port = tcp_port;
                list[count].cores = cores;
                list[count].hits = 0;
                printf("[UDP] Discovered server %s:%d (cores: %d)\n",
                       inet_ntoa(list[count].addr), tcp_port, cores);
                count++;
            }
        }
    }

    close(sockfd);
    return count;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Usage: %s <total_points> [broadcast_ip]\n", argv[0]);
        printf("Example: %s 600000000\n", argv[0]);
        return 1;
    }

    long long total_points = atoll(argv[1]);
    const char* custom_bcast = (argc >= 3) ? argv[2] : NULL;

    ServerNode servers[MAX_SERVERS];
    int n_servers = discover_servers(servers, MAX_SERVERS, custom_bcast);
    if (n_servers <= 0) {
        printf("No compute servers found.\n");
        return 1;
    }

    int total_cores = 0;
    for (int i = 0; i < n_servers; i++) {
        total_cores += servers[i].cores;
    }
    printf("\nCluster summary: %d server(s) | Total CPU cores: %d\n", n_servers, total_cores);

    struct timespec t_start, t_end;
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    pthread_t* tids = malloc(sizeof(pthread_t) * n_servers);
    long long distributed = 0;

    // Пропорциональная балансировка нагрузки по числу ядер
    for (int i = 0; i < n_servers; i++) {
        servers[i].a = 0.0;
        servers[i].b = 1.0;

        if (i == n_servers - 1) {
            servers[i].points = total_points - distributed;
        } else {
            servers[i].points = (total_points * servers[i].cores) / total_cores;
        }
        distributed += servers[i].points;

        printf("[Balance] %s:%d (%d cores, %.1f%%) <- %lld points\n",
               inet_ntoa(servers[i].addr), servers[i].port,
               servers[i].cores, 100.0 * servers[i].cores / total_cores,
               servers[i].points);

        pthread_create(&tids[i], NULL, handler_client, &servers[i]);
    }

    long long total_hits = 0;
    for (int i = 0; i < n_servers; i++) {
        pthread_join(tids[i], NULL);
        total_hits += servers[i].hits;
    }
    free(tids);

    clock_gettime(CLOCK_MONOTONIC, &t_end);
    double elapsed = (t_end.tv_sec - t_start.tv_sec) + (t_end.tv_nsec - t_start.tv_nsec) * 1e-9;

    double integral = 1.0 * ((double)total_hits / (double)total_points);
    printf("\n=== Final Result ===\n");
    printf("Integral = %.8f (exact = 0.33333333)\n", integral);
    printf("Time     = %.4f sec\n", elapsed);

    return 0;
}

void* handler_client(void* arg) {
    ServerNode* srv = (ServerNode*)arg;
    int sockfd;
    struct sockaddr_in servaddr;
    char buf[MAXLINE];

    if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
        perror("socket");
        return NULL;
    }

    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr = srv->addr;
    servaddr.sin_port = htons(srv->port);

    if (connect(sockfd, (struct sockaddr*)&servaddr, sizeof(servaddr)) == -1) {
        perror("connect");
        close(sockfd);
        return NULL;
    }

    snprintf(buf, sizeof(buf), "TASK %.10f %.10f %lld", srv->a, srv->b, srv->points);
    if (write(sockfd, buf, strlen(buf)) == -1) {
        perror("write");
        close(sockfd);
        return NULL;
    }

    int len = read(sockfd, buf, MAXLINE - 1);
    if (len == -1) {
        perror("read");
    } else if (len > 0) {
        buf[len] = '\0';
        long long hits = 0, pts = 0;
        if (sscanf(buf, "RESULT %lld %lld", &hits, &pts) == 2) {
            srv->hits = hits;
        }
    }

    close(sockfd);
    return NULL;
}

