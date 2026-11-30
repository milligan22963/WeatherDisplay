#include "ws/battery.h"

#include <cstdio>

namespace ws {

namespace {
struct Point {
    int mv, pct;
};
// A typical 1S LiPo discharge curve at a light load.
constexpr Point kCurve[] = {{3300, 0},  {3600, 5},  {3740, 10}, {3790, 15}, {3840, 25}, {3870, 35}, {3910, 45},
                            {3950, 55}, {3980, 65}, {4020, 75}, {4080, 85}, {4110, 90}, {4150, 95}, {4200, 100}};
constexpr int kCurveN = sizeof(kCurve) / sizeof(kCurve[0]);

int median3(int a, int b, int c) {
    if (a > b) { int t = a; a = b; b = t; }
    if (b > c) { int t = b; b = c; c = t; }
    return a > b ? a : b;
}
}  // namespace

int batteryPercent(int mv) {
    if (mv <= kCurve[0].mv) return 0;
    if (mv >= kCurve[kCurveN - 1].mv) return 100;
    for (int i = 1; i < kCurveN; i++) {
        if (mv <= kCurve[i].mv) {
            int span = kCurve[i].mv - kCurve[i - 1].mv;
            int into = mv - kCurve[i - 1].mv;
            return kCurve[i - 1].pct + (kCurve[i].pct - kCurve[i - 1].pct) * into / span;
        }
    }
    return 100;
}

const char* batteryStateName(BatteryState s) {
    switch (s) {
        case BatteryState::Full: return "full";
        case BatteryState::Charging: return "charging";
        case BatteryState::Discharging: return "discharging";
        case BatteryState::Steady: return "steady";
        default: return "unknown";
    }
}

void BatteryMonitor::add(int millivolts) {
    mv_[head_] = millivolts;
    head_ = (head_ + 1) % kHistory;
    if (count_ < kHistory) count_++;
}

BatteryState BatteryMonitor::state() const {
    if (!valid()) return BatteryState::Unknown;
    if (count_ >= kMinTrend) {
        // Median of the newest three against the oldest three, so one noisy reading cannot flip the verdict.
        int oldest = median3(at(0), at(1), at(2));
        int newest = median3(at(count_ - 1), at(count_ - 2), at(count_ - 3));
        if (newest - oldest >= kTrendMv) return BatteryState::Charging;
        if (oldest - newest >= kTrendMv) return BatteryState::Discharging;
    }
    return latest() >= kFullMv ? BatteryState::Full : BatteryState::Steady;
}

std::string BatteryMonitor::describe() const {
    if (!valid()) return "no reading";
    char buf[64];
    snprintf(buf, sizeof(buf), "%d.%02d V, about %d%%, %s", millivolts() / 1000, (millivolts() % 1000) / 10, percent(),
             batteryStateName(state()));
    return buf;
}

}  // namespace ws
