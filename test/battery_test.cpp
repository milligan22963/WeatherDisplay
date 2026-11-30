#include "check.h"
#include "ws/battery.h"

using namespace ws;

static BatteryMonitor feed(int from, int to, int n) {  // n samples ramping from..to
    BatteryMonitor m;
    for (int i = 0; i < n; i++) m.add(from + (to - from) * i / (n > 1 ? n - 1 : 1));
    return m;
}

int main() {
    // Percent: the curve's own points, clamping, and no step backwards anywhere.
    CHECK(batteryPercent(4200) == 100 && batteryPercent(4300) == 100);
    CHECK(batteryPercent(3300) == 0 && batteryPercent(2000) == 0);
    CHECK(batteryPercent(3910) == 45);
    CHECK(batteryPercent(3895) > 35 && batteryPercent(3895) < 45);  // between two points: interpolated
    for (int mv = 3000; mv < 4300; mv++) CHECK(batteryPercent(mv + 1) >= batteryPercent(mv));

    // No samples, or something that is not a battery.
    {
        BatteryMonitor m;
        CHECK(!m.valid() && m.state() == BatteryState::Unknown && !m.low());
        CHECK(m.describe() == "no reading");
        m.add(0);
        CHECK(!m.valid() && m.state() == BatteryState::Unknown && m.describe() == "no reading");
    }

    // Trend. Too few samples to call one: judged on the level alone.
    {
        BatteryMonitor m = feed(3900, 3800, 5);
        CHECK(m.state() == BatteryState::Steady);
        BatteryMonitor full = feed(4190, 4190, 3);
        CHECK(full.state() == BatteryState::Full);
    }
    CHECK(feed(3900, 3900, 12).state() == BatteryState::Steady);
    CHECK(feed(3800, 3860, 12).state() == BatteryState::Charging);
    CHECK(feed(3900, 3840, 12).state() == BatteryState::Discharging);
    CHECK(feed(4190, 4195, 12).state() == BatteryState::Full);         // flat near the top: charged, or no cell
    CHECK(feed(3900, 3905, 12).state() == BatteryState::Steady);       // a few mV is noise
    CHECK(feed(4120, 4190, 12).state() == BatteryState::Charging);     // still rising at the top: not full yet
    CHECK(feed(4190, 4120, 12).state() == BatteryState::Discharging);  // falling from full

    // One noisy sample does not flip a steady battery.
    {
        BatteryMonitor m = feed(3900, 3900, 11);
        m.add(3850);
        CHECK(m.state() == BatteryState::Steady);
    }

    // The history is a window: old samples fall out.
    {
        BatteryMonitor m = feed(3900, 3840, 12);
        CHECK(m.state() == BatteryState::Discharging);
        for (int i = 0; i < 12; i++) m.add(3840);
        CHECK(m.state() == BatteryState::Steady);
    }

    // Low: only while discharging and below the threshold.
    CHECK(feed(3800, 3700, 12).low());
    CHECK(!feed(3900, 3840, 12).low());          // discharging but still healthy
    CHECK(!feed(3700, 3700, 12).low());          // low level but not discharging (steady): no warning
    CHECK(!feed(3600, 3700, 12).low());          // low level but charging

    CHECK(feed(3910, 3910, 12).describe() == "3.91 V, about 45%, steady");
    CHECK(feed(3900, 3840, 12).describe() == "3.84 V, about 25%, discharging");
    return checkFailures();
}
