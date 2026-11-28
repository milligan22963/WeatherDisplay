#pragma once

#include <cstdint>

#include "ws/config.h"

namespace ws {

constexpr int kNoReading = -1;

struct PowerInputs {
    int localHour = 12;             // 0-23, from the forecast's UTC offset
    int distanceMm = kNoReading;    // ToF; kNoReading if the sensor is missing or failed
    float lux = -1;                 // ambient; negative if the sensor is missing or failed
    bool alertActive = false;       // a weather warning is up: keep the screen on, and readable
};

struct Decision {
    bool screenOn = true;
    int brightness = 100;           // percent, meaningful when screenOn
};

// Backlight policy: night lockout, presence, and ambient-light dimming between minBrightness and
// maxBrightness.
//
// No hardware access: the firmware feeds it readings and applies the Decision. Call update()
// at a steady rate (~10 Hz); the brightness smoothing is per call.
class PowerPolicy {
public:
    explicit PowerPolicy(const Config& c) : cfg_(c) {}

    // Night hours and brightness limits can be changed on the settings screen while running.
    void setConfig(const Config& c) { cfg_ = c; }

    // A touch overrides night mode and absence for kPeekMs, so a glance at the
    // time works at 3 a.m.
    void wake(uint32_t nowMs);

    Decision update(const PowerInputs& in, uint32_t nowMs);

    static bool isNight(int hour, int startHour, int endHour);
    static int luxToBrightness(float lux, int minPct, int maxPct);

    static constexpr uint32_t kPeekMs = 15000;
    static constexpr int kAlertMinBrightness = 60;    // floor while a warning is up, even at night
    static constexpr uint32_t kAbsentHoldMs = 30000;  // stay on after the last presence

private:
    Config cfg_;
    bool woke_ = false;
    uint32_t wokeAt_ = 0;
    bool seenPresent_ = false;
    uint32_t presentAt_ = 0;
    float smoothed_ = -1;
};

}  // namespace ws
