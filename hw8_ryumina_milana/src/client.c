#define _GNU_SOURCE
#include <string.h>
#include <stdlib.h>

#include <arpa/inet.h>
#include <assert.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <pthread.h>

#include "client.h"
#include "config.h"
#include "logger.h"
#include "udp_discovery.h"
#include "tcp_client.h"

typedef struct {
    const struct ServerInfo *server;
    struct Task task;
    struct Result result;
    int status;
} TaskJob;

static void* task_worker(void *arg) {
    TaskJob *job = (TaskJob*)arg;
    struct Result res = {0};

    if (send_task_to_server(job->server, &job->task, &res) < 0) {
        job->status = -1;
        return NULL;
    }

    job->result = res;
    job->status = 0;
    return NULL;
}

IPList* create_iplist() {
    IPList *list = (IPList*)calloc(1, sizeof(IPList));
    if (!list) {
        ELOG_("Failed to allocate memory for IP list");
        return NULL;
    }

    list->capacity = 4;
    list->count = 0;
    list->ip_addresses = (char**)calloc(list->capacity, sizeof(char*));

    if (!list->ip_addresses) {
        ELOG_("Failed to allocate memory for IP addresses");
        free(list);
        return NULL;
    }

    return list;
}

void add_ip(IPList *list, const char *ip) {
    assert(list);

    if (list->count >= list->capacity) {
        list->capacity *= 2;
        list->ip_addresses = (char**)realloc(list->ip_addresses,
                                             list->capacity * sizeof(char*));
        if (!list->ip_addresses) {
            ELOG_("Failed to reallocate memory for IP addresses");
            return;
        }
    }

    list->ip_addresses[list->count] = strdup(ip);
    if (!list->ip_addresses[list->count]) {
        ELOG_("Failed to duplicate IP address");
        return;
    }
    list->count++;
}

void free_iplist(IPList *list) {
    assert(list);

    for (int i = 0; i < list->count; i++) {
        free(list->ip_addresses[i]);
    }

    free(list->ip_addresses);
    free(list);
}

int discover_servers(ClientConfig *cfg) {
    assert(cfg);

    if (cfg->use_broadcast) {
        DLOG_("Discovering servers via UDP broadcast (timeout: %d seconds)...", cfg->timeout);

        int discovered = discover_servers_udp(&cfg->server_list, cfg->timeout);
        if (discovered <= 0) {
            ELOG_("No servers found via UDP broadcast");
            return -1;
        }

        DLOG_("Discovered %d server(s) via UDP broadcast", discovered);

        return discovered;
    } else {
        DLOG_("Using %zu specified server(s)", cfg->server_list.count);

        return cfg->server_list.count;
    }
}

void log_computation_parameters(const ClientConfig *cfg) {
    assert(cfg);

    int total_rectangles = cfg->num_rectangles_sqrt * cfg->num_rectangles_sqrt;

    DLOG_("Computing integral from [%.3f, %.3f] x [%.3f, %.3f]",
           cfg->x_min, cfg->x_max, cfg->y_min, cfg->y_max);

    DLOG_("Requested grid: %dx%d = %d rectangles",
           cfg->num_rectangles_sqrt, cfg->num_rectangles_sqrt, total_rectangles);

    DLOG_("Available servers: %zu", cfg->server_list.count);
}

int validate_server_count(const ClientConfig *cfg) {
    assert(cfg);

    int total_rectangles = cfg->num_rectangles_sqrt * cfg->num_rectangles_sqrt;

    if (cfg->server_list.count == 0) {
        ELOG_("No servers available");
        return -1;
    }

    DLOG_("Distributing %d rectangles across %zu available server(s)",
           total_rectangles, cfg->server_list.count);

    return 0;
}


double compute_integral_distributed(const ClientConfig *cfg) {
    assert(cfg);

    size_t num_servers = cfg->server_list.count;
    if (num_servers == 0) {
        ELOG_("No servers available");
        return 0.0;
    }

    int n = cfg->num_rectangles_sqrt;
    size_t total_rectangles = (size_t)n * (size_t)n;

    double dx = (cfg->x_max - cfg->x_min) / n;
    double dy = (cfg->y_max - cfg->y_min) / n;

    TaskJob *jobs = (TaskJob*)calloc(total_rectangles, sizeof(*jobs));
    if (!jobs) {
        ELOG_("Failed to allocate jobs array");
        return 0.0;
    }

    pthread_t *threads = (pthread_t*)calloc(total_rectangles, sizeof(*threads));
    if (!threads) {
        ELOG_("Failed to allocate threads array");
        free(jobs);
        return 0.0;
    }

    // Считаем веса серверов по ядрам для пропорционального распределения прямоугольников
    size_t *server_cores = (size_t*)calloc(num_servers, sizeof(size_t));
    size_t total_cores = 0;
    for (size_t i = 0; i < num_servers; i++) {
        server_cores[i] = cfg->server_list.servers[i].cores > 0 ? cfg->server_list.servers[i].cores : 1;
        total_cores += server_cores[i];
    }

    // Создаём задачи для каждого прямоугольника сетки n x n
    size_t rect_idx = 0;
    size_t current_server = 0;
    size_t assigned_to_current = 0;

    for (int ix = 0; ix < n; ix++) {
        for (int iy = 0; iy < n; iy++) {
            // Переходим к следующему серверу пропорционально его ядрам
            size_t quota = (total_rectangles * server_cores[current_server] + total_cores - 1) / total_cores;
            if (assigned_to_current >= quota && current_server + 1 < num_servers) {
                current_server++;
                assigned_to_current = 0;
            }

            double rx_min = cfg->x_min + ix * dx;
            double rx_max = (ix == n - 1) ? cfg->x_max : rx_min + dx;
            double ry_min = cfg->y_min + iy * dy;
            double ry_max = (iy == n - 1) ? cfg->y_max : ry_min + dy;

            jobs[rect_idx].server = &cfg->server_list.servers[current_server];
            jobs[rect_idx].task.x_min = rx_min;
            jobs[rect_idx].task.x_max = rx_max;
            jobs[rect_idx].task.y_min = ry_min;
            jobs[rect_idx].task.y_max = ry_max;
            jobs[rect_idx].task.num_points = cfg->points_per_rectangle;
            jobs[rect_idx].status = -1;

            DLOG_("Sending rect %zu (%d,%d) to %s (x: [%.3f, %.3f], y: [%.3f, %.3f], points: %zu)",
                   rect_idx, ix, iy, inet_ntoa(jobs[rect_idx].server->addr),
                   rx_min, rx_max, ry_min, ry_max, jobs[rect_idx].task.num_points);

            int rc = pthread_create(&threads[rect_idx], NULL, task_worker, &jobs[rect_idx]);
            if (rc != 0) {
                ELOG_("pthread_create failed: %s", strerror(rc));
                jobs[rect_idx].status = -1;
            }

            assigned_to_current++;
            rect_idx++;
        }
    }

    double total_result = 0.0;
    size_t success_count = 0;

    for (size_t i = 0; i < total_rectangles; i++) {
        if (threads[i]) {
            pthread_join(threads[i], NULL);
        }

        if (jobs[i].status == 0) {
            total_result += jobs[i].result.integral_value;
            success_count++;
        } else {
            ELOG_("Failed to get result for rect %zu from %s",
                   i, inet_ntoa(jobs[i].server->addr));
        }
    }

    DLOG_("Processed %zu/%zu rectangles successfully", success_count, total_rectangles);

    free(server_cores);
    free(threads);
    free(jobs);

    return total_result;
}

