#include "ws/diagnostics.h"

#include <cstdio>

namespace ws {

std::string formatUptime(int64_t seconds) {
    char buf[32];
    if (seconds < 60) return "up <1m";
    int64_t minutes = seconds / 60;
    if (minutes < 60) {
        snprintf(buf, sizeof(buf), "up %lldm", (long long)minutes);
    } else if (minutes < 24 * 60) {
        snprintf(buf, sizeof(buf), "up %lldh %02lldm", (long long)(minutes / 60), (long long)(minutes % 60));
    } else {
        int64_t hours = minutes / 60;
        snprintf(buf, sizeof(buf), "up %lldd %02lldh", (long long)(hours / 24), (long long)(hours % 24));
    }
    return buf;
}

std::string formatAgo(int64_t seconds) {
    char buf[32];
    if (seconds < 60) return "just now";
    int64_t minutes = seconds / 60;
    if (minutes < 60) snprintf(buf, sizeof(buf), "%lld min ago", (long long)minutes);
    else if (minutes < 24 * 60) snprintf(buf, sizeof(buf), "%lld h ago", (long long)(minutes / 60));
    else snprintf(buf, sizeof(buf), "%lld d ago", (long long)(minutes / (24 * 60)));
    return buf;
}

}  // namespace ws
