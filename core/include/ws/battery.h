#pragma once

#include <cstdint>
#include <string>

namespace ws {

// Single-cell LiPo state from the board's battery divider (BAT_ADC reads half the cell voltage; the firmware doubles
// it). Everything here is an estimate: the percentage comes from the cell voltage alone, which sags under load, and
// the charging / discharging verdict comes from the voltage trend over a few minutes, because nothing on the board
// says whether USB is present. With no cell fitted the charger holds the pin near 4.2 V, which reads as "full".

// Approximate state of charge, 0-100, from the cell voltage in millivolts.
int batteryPercent(int millivolts);

enum class BatteryState { Unknown, Full, Charging, Discharging, Steady };

const char* batteryStateName(BatteryState s);

// Collects voltage samples (the firmware adds one about every 30 s) and reports the latest reading and trend.
class BatteryMonitor {
public:
    static constexpr int kHistory = 12;     // about 5.5 minutes at one sample per 30 s
    static constexpr int kMinTrend = 6;     // samples needed before a trend is called
    static constexpr int kTrendMv = 10;     // change that counts as charging or discharging
    static constexpr int kFullMv = 4150;    // at or above this and not falling, the cell is full (or absent)
    static constexpr int kLowMv = 3750;     // discharging below this: the board browns out soon after
    static constexpr int kSaneMinMv = 2500; // below this the reading is not a battery at all

    void add(int millivolts);
    bool valid() const { return count_ > 0 && latest() >= kSaneMinMv; }
    int millivolts() const { return latest(); }
    int percent() const { return batteryPercent(latest()); }
    BatteryState state() const;
    bool low() const { return state() == BatteryState::Discharging && latest() < kLowMv; }
    std::string describe() const;  // "3.91 V, about 45%, discharging"

private:
    int latest() const { return count_ ? mv_[(head_ + kHistory - 1) % kHistory] : 0; }
    int at(int i) const { return mv_[(head_ + kHistory - count_ + i) % kHistory]; }  // 0 = oldest kept

    int mv_[kHistory] = {};
    int count_ = 0;
    int head_ = 0;  // next slot to write
};

}  // namespace ws
