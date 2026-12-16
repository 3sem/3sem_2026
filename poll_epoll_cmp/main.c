#include <stdio.h>

#include "benchmark.h"

int main(void) {
    const size_t dCounts[] = {1, 2, 5, 10, 20, 50, 100, 200,
                             500, 1000, 2000, 5000, GROUP_PIPES, 20000, 50000};

    const size_t readyCounts[] = {10, 100, 1000, GROUP_PIPES};

    puts("mode,count,ready_count,iterations,total_ns,ns_per_iteration");
    for (size_t i = 0; i < sizeof(dCounts) / sizeof(dCounts[0]); ++i) {
        errorCode_t result = runComparison(dCounts[i], 1);
        if (result != errSUCCESS) {
            return result;
        }
    }
    for (size_t i = 0; i < sizeof(readyCounts) / sizeof(readyCounts[0]); ++i) {
        errorCode_t result = runComparison(GROUP_PIPES, readyCounts[i]);
        if (result != errSUCCESS) {
            return result;
        }
    }

    return errSUCCESS;
}
