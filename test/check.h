#pragma once

// Minimal test harness: CHECK records a failure and carries on, so one run
// reports everything that's wrong. main() returns the failure count.

#include <cstdio>
#include <cstdlib>

inline int& checkFailures() {
    static int n = 0;
    return n;
}

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            checkFailures()++;                                               \
        }                                                                    \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
