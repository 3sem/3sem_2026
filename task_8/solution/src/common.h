#ifndef COMMON_H
#define COMMON_H

#include <math.h>

/* UDP-порт, на котором серверы ждут широковещательный запрос клиента */
#define DISCOVERY_PORT 50000

/*
 * Протокол, всё текстом:
 *   клиент -> broadcast UDP:  MC_DISCOVER
 *   сервер -> клиент UDP:     MC_HERE <tcp_порт>
 *   клиент -> сервер TCP:     TASK <a> <b> <ymax> <точек> <seed>\n
 *   сервер -> клиент TCP:     RESULT <попаданий>\n
 */
#define MSG_DISCOVER "MC_DISCOVER"
#define MSG_HERE     "MC_HERE"

/* интеграл sin(x) на [0, pi], точный ответ 2 */
#define X_FROM 0.0
#define X_TO   M_PI
#define Y_MAX  1.0

static inline double f(double x)
{
    return sin(x);
}

#endif
