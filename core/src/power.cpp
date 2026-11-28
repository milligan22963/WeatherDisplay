#include "ws/power.h"

#include <algorithm>
#include <cmath>

namespace ws {

bool PowerPolicy::isNight(int hour, int startHour, int endHour) {
    if (startHour == endHour) return false;
    if (startHour > endHour) return hour >= startHour || hour < endHour;  // spans midnight
    return hour >= startHour && hour < endHour;
}

// Perceived brightness is roughly logarithmic in lux, so scale across the two
// decades from a dark room (5 lx) to a bright one (500 lx) rather than linearly.
int PowerPolicy::luxToBrightness(float lux, int minPct, int maxPct) {
    if (lux < 0) return (minPct + maxPct) / 2;
    if (lux <= 5) return minPct;
    float t = std::min(1.0f, std::log10(lux / 5.0f) / 2.0f);
    return minPct + (int)std::lround(t * (maxPct - minPct));
}

void PowerPolicy::wake(uint32_t nowMs) {
    woke_ = true;
    wokeAt_ = nowMs;
}

Decision PowerPolicy::update(const PowerInputs& in, uint32_t nowMs) {
    if (woke_ && (uint32_t)(nowMs - wokeAt_) >= kPeekMs) woke_ = false;

    // A failed ToF sensor counts as "present": a dark screen you can't explain is
    // worse than one that stays lit.
    bool present = in.distanceMm == kNoReading || in.distanceMm < cfg_.presenceMm;
    if (present) {
        seenPresent_ = true;
        presentAt_ = nowMs;
    }
    bool held = seenPresent_ && (uint32_t)(nowMs - presentAt_) < kAbsentHoldMs;

    bool night = isNight(in.localHour, cfg_.nightStartHour, cfg_.nightEndHour);
    bool on = woke_ || in.alertActive || (!night && (present || held));

    Decision d;
    d.screenOn = on;
    if (!on) {
        smoothed_ = -1;  // next turn-on starts at the target, not a stale value
        d.brightness = 0;
        return d;
    }

    float target = (float)luxToBrightness(in.lux, cfg_.minBrightness, cfg_.maxBrightness);
    if (in.alertActive) target = std::max(target, (float)std::min(kAlertMinBrightness, cfg_.maxBrightness));
    smoothed_ = smoothed_ < 0 ? target : smoothed_ + (target - smoothed_) * 0.1f;
    d.brightness = (int)std::lround(smoothed_);
    return d;
}

}  // namespace ws
