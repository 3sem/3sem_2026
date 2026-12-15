#include <stdio.h>

#include "benchmark.h"

int main(void) {
    const size_t counts[] = {10, 100, 1000, 5000, 10000};
    size_t countSize = sizeof(counts) / sizeof(counts[0]);

    puts("mode,count,iterations,total_ns,ns_per_iteration");
    for (size_t i = 0; i < countSize; ++i) {
        for (int repeat = 0; repeat < REPEATS; ++repeat) {
            bool firstEpoll = repeat % 2 != 0;
            errorCode_t result = runBenchmark(firstEpoll, counts[i]);
            if (result != errSUCCESS) {
                return result;
            }
            result = runBenchmark(!firstEpoll, counts[i]);
            if (result != errSUCCESS) {
                return result;
            }
        }
    }
    return errSUCCESS;
}
