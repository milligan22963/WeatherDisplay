#include "check.h"
#include "ws/power.h"
#include "ws/views.h"

using namespace ws;

static PowerInputs day(int distance, float lux = 300) {
    PowerInputs in;
    in.localHour = 12;
    in.distanceMm = distance;
    in.lux = lux;
    return in;
}

int main() {
    Config cfg;  // night 22-6, brightness 15-100, presence 1000 mm

    // Night window, including one that spans midnight and one that doesn't.
    CHECK(PowerPolicy::isNight(23, 22, 6));
    CHECK(PowerPolicy::isNight(5, 22, 6));
    CHECK(!PowerPolicy::isNight(6, 22, 6));
    CHECK(!PowerPolicy::isNight(12, 22, 6));
    CHECK(PowerPolicy::isNight(3, 1, 5));
    CHECK(!PowerPolicy::isNight(5, 1, 5));
    CHECK(!PowerPolicy::isNight(3, 4, 4));  // equal = never

    // Lux curve: clamped at both ends, log in between (50 lx is halfway up two decades).
    CHECK(PowerPolicy::luxToBrightness(0, 15, 100) == 15);
    CHECK(PowerPolicy::luxToBrightness(5, 15, 100) == 15);
    CHECK(PowerPolicy::luxToBrightness(500, 15, 100) == 100);
    CHECK(PowerPolicy::luxToBrightness(60000, 15, 100) == 100);
    CHECK(PowerPolicy::luxToBrightness(50, 0, 100) == 50);
    CHECK(PowerPolicy::luxToBrightness(-1, 20, 80) == 50);  // sensor missing: middle

    {  // Present by day: on at the ambient target, immediately.
        PowerPolicy p(cfg);
        Decision d = p.update(day(400, 500), 0);
        CHECK(d.screenOn && d.brightness == 100);
    }
    {  // Walking away keeps the screen on for the hold time, then turns it off.
        PowerPolicy p(cfg);
        p.update(day(400), 0);
        CHECK(p.update(day(8190), 10000).screenOn);
        CHECK(p.update(day(8190), PowerPolicy::kAbsentHoldMs - 1).screenOn);
        CHECK(!p.update(day(8190), PowerPolicy::kAbsentHoldMs).screenOn);
        CHECK(p.update(day(300), PowerPolicy::kAbsentHoldMs + 100).screenOn);  // comes back
    }
    {  // Never seen anyone since boot: stays dark rather than holding on.
        PowerPolicy p(cfg);
        CHECK(!p.update(day(8190), 0).screenOn);
    }
    {  // Failed ToF sensor counts as present.
        PowerPolicy p(cfg);
        CHECK(p.update(day(kNoReading), 0).screenOn);
    }
    {  // Night lockout beats presence; a touch peeks for kPeekMs, then it goes dark again.
        PowerPolicy p(cfg);
        PowerInputs in = day(300);
        in.localHour = 23;
        CHECK(!p.update(in, 0).screenOn);
        p.wake(1000);
        CHECK(p.update(in, 2000).screenOn);
        CHECK(p.update(in, 1000 + PowerPolicy::kPeekMs - 1).screenOn);
        CHECK(!p.update(in, 1000 + PowerPolicy::kPeekMs).screenOn);
    }
    {  // Brightness eases toward a new target instead of jumping, and restarts at target after off.
        PowerPolicy p(cfg);
        CHECK(p.update(day(300, 500), 0).brightness == 100);
        int b = p.update(day(300, 0), 100).brightness;
        CHECK(b < 100 && b > 15);
        PowerPolicy q(cfg);
        q.update(day(300, 500), 0);
        q.update(day(8190, 500), PowerPolicy::kAbsentHoldMs + 1);  // off
        CHECK(q.update(day(300, 0), PowerPolicy::kAbsentHoldMs + 2).brightness == 15);
    }
    {  // The 32-bit millisecond clock wraps after ~49 days; the hold must survive it.
        PowerPolicy p(cfg);
        uint32_t t = 0xFFFFFFFFu - 1000;
        p.update(day(300), t);
        CHECK(p.update(day(8190), t + 5000).screenOn);  // wrapped past zero
    }

    {  // A warning overrides night mode and absence, and keeps the screen readable.
        PowerPolicy p(cfg);
        PowerInputs in = day(8190, 0);  // nobody there, dark room
        in.localHour = 3;               // night
        CHECK(!p.update(in, 0).screenOn);
        in.alertActive = true;
        Decision d = p.update(in, 100);
        CHECK(d.screenOn && d.brightness >= PowerPolicy::kAlertMinBrightness);
        in.alertActive = false;
        CHECK(!p.update(in, 200).screenOn);  // and lets go when it clears

        Config dim = cfg;
        dim.maxBrightness = 40;  // the floor never exceeds the configured maximum
        PowerPolicy q(dim);
        in.alertActive = true;
        CHECK(q.update(in, 0).brightness == 40);
    }

    {  // Settings changed at runtime take effect without losing state.
        PowerPolicy p(cfg);
        PowerInputs in = day(300, 500);
        CHECK(p.update(in, 0).brightness == 100);
        Config low = cfg;
        low.maxBrightness = 40;
        p.setConfig(low);
        Decision d = p.update(in, 100);
        CHECK(d.screenOn && d.brightness < 100);  // eases toward the new ceiling
        in.localHour = 3;
        in.distanceMm = 8190;  // nobody there, so only the night rule is in play
        CHECK(!p.update(in, 150).screenOn);  // 3 a.m. is still night under 22-6 ...
        low.nightStartHour = 4;
        low.nightEndHour = 5;
        p.setConfig(low);
        in.distanceMm = 300;  // ... and with someone present, no longer night under 4-5
        CHECK(p.update(in, 200).screenOn);
    }

    ViewState v;
    CHECK(v.current() == View::Daily);
    v.next();
    CHECK(v.current() == View::Hourly);
    v.next();
    CHECK(v.current() == View::Weekly);
    v.next();
    CHECK(v.current() == View::Sun);
    v.next();
    CHECK(v.current() == View::Daily);
    v.prev();
    CHECK(v.current() == View::Sun);

    return checkFailures();
}
