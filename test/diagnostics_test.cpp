#include "check.h"
#include "ws/diagnostics.h"

using namespace ws;

int main() {
    CHECK(formatUptime(-5) == "up <1m");  // a clock that stepped backwards must not print nonsense
    CHECK(formatUptime(0) == "up <1m");
    CHECK(formatUptime(59) == "up <1m");
    CHECK(formatUptime(60) == "up 1m");
    CHECK(formatUptime(59 * 60 + 59) == "up 59m");
    CHECK(formatUptime(3600) == "up 1h 00m");
    CHECK(formatUptime(3 * 3600 + 12 * 60 + 40) == "up 3h 12m");
    CHECK(formatUptime(24 * 3600 - 1) == "up 23h 59m");
    CHECK(formatUptime(24 * 3600) == "up 1d 00h");
    CHECK(formatUptime(27 * 3600 + 1800) == "up 1d 03h");
    CHECK(formatUptime(50LL * 24 * 3600 + 5 * 3600) == "up 50d 05h");  // past the 49-day wrap of millis()

    CHECK(formatAgo(-1) == "just now");
    CHECK(formatAgo(59) == "just now");
    CHECK(formatAgo(60) == "1 min ago");
    CHECK(formatAgo(15 * 60 + 30) == "15 min ago");
    CHECK(formatAgo(59 * 60) == "59 min ago");
    CHECK(formatAgo(3600) == "1 h ago");
    CHECK(formatAgo(5 * 3600 + 1800) == "5 h ago");
    CHECK(formatAgo(24 * 3600) == "1 d ago");
    CHECK(formatAgo(3 * 24 * 3600 + 7200) == "3 d ago");
    return checkFailures();
}
