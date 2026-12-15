#ifndef COMMON_H
#define COMMON_H

#include <math.h>

#define SHM_NAME "/mc_integral"

/* Считаем интеграл sin(x) на [0, pi], точный ответ 2. */
#define X_FROM 0.0
#define X_TO   M_PI
#define Y_MAX  1.0

static inline double f(double x)
{
    return sin(x);
}

/*
 * Содержимое разделяемой памяти.
 * У каждого потока своя ячейка hits[i], поэтому потоки пишут
 * без синхронизации: в одну и ту же ячейку никто, кроме владельца, не пишет.
 */
struct mc_shared {
    int ready;          /* 1 - все потоки завершились, данные можно читать */
    int nthreads;
    long long npoints;
    double seconds;     /* время расчёта в программе А */
    long long hits[];   /* nthreads ячеек */
};

#endif
