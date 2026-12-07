#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "ws/weather.h"

using namespace ws;

static std::string fixture(const char* name) {
    std::ifstream f(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main() {
    // A real response captured from api.open-meteo.com for New York using buildForecastQuery().
    std::string body = fixture("forecast.json");
    CHECK(!body.empty());

    Forecast f;
    std::string err;
    CHECK(parseForecast(body.data(), body.size(), f, err));
    CHECK(f.hourly.size() == 24);
    CHECK(f.daily.size() == 7);
    CHECK(f.utcOffsetSeconds == -18000);
    CHECK(f.current.code == 3 && f.current.isDay);
    CHECK_NEAR(f.current.temp, 68.6, 1e-3);
    CHECK_NEAR(f.current.feelsLike, 70.1, 1e-3);
    CHECK_NEAR(f.current.humidity, 83, 1e-3);
    CHECK_NEAR(f.daily[0].high, 73.1, 1e-3);
    CHECK_NEAR(f.daily[0].low, 61.4, 1e-3);
    CHECK(f.daily[0].code == 51 && f.daily[0].precipProb == 28);  // drizzle
    CHECK(f.daily[1].code == 65 && f.daily[1].precipProb == 96);  // heavy rain
    CHECK(f.daily[2].code == 3 && f.daily[2].precipProb == 16);

    // Sunrise and sunset (real values; New York in early November, 10 h 17 min of daylight).
    CHECK(f.daily[0].sunrise == 1793878265 && f.daily[0].sunset - f.daily[0].sunrise == 36994);
    CHECK(daylightSeconds(f.daily[0]) == 36994);
    for (const DayPoint& d : f.daily) CHECK(d.sunrise > d.time && d.sunset > d.sunrise);
    CHECK(daylightSeconds(f.daily[6]) < daylightSeconds(f.daily[0]));  // days are shortening

    // The next sun event: before sunrise, by day, after sunset (then tomorrow's sunrise).
    {
        const DayPoint& d0 = f.daily[0];
        const DayPoint& d1 = f.daily[1];
        SunEvent e = nextSunEvent(f, d0.sunrise - 600);
        CHECK(e.valid && e.rising && e.time == d0.sunrise);
        e = nextSunEvent(f, d0.sunrise + 3600);
        CHECK(e.valid && !e.rising && e.time == d0.sunset);
        e = nextSunEvent(f, d0.sunset + 60);
        CHECK(e.valid && e.rising && e.time == d1.sunrise);
        e = nextSunEvent(f, f.daily.back().sunset + 60);  // nothing left in the data
        CHECK(!e.valid);
        Forecast none = f;
        for (DayPoint& d : none.daily) d.sunrise = d.sunset = 0;  // polar day or night
        CHECK(!nextSunEvent(none, f.time).valid && daylightSeconds(none.daily[0]) == 0);
    }
    CHECK(f.hourly.front().time <= f.time && f.time < f.hourly[1].time);

    // Query reflects units.
    Config c;
    c.lat = 40.71;
    c.lon = -74.01;
    std::string q = buildForecastQuery(c);
    CHECK(q.find("latitude=40.7100") != std::string::npos);
    CHECK(q.find("temperature_unit=fahrenheit") != std::string::npos);
    c.metric = true;
    q = buildForecastQuery(c);
    CHECK(q.find("temperature_unit=celsius") != std::string::npos && q.find("wind_speed_unit=kmh") != std::string::npos);

    // API error bodies surface the reason rather than a generic parse failure.
    const char* bad = R"({"error":true,"reason":"Latitude must be in range of -90 to 90"})";
    CHECK(!parseForecast(bad, std::string(bad).size(), f, err) && err.find("Latitude") != std::string::npos);
    CHECK(!parseForecast("{}", 2, f, err));

    // Local time. 1793484000 is 2026-10-31 22:00 UTC, so 18:00 at -04:00; a Saturday.
    CHECK(localHour(1793484000, -14400) == 18);
    CHECK(localHour(1793484000, 0) == 22);
    CHECK(localWeekday(1793484000, -14400) == 6);
    CHECK(localHour(0, -3600) == 23);  // wraps below midnight

    // Storm outlook: thunder now, within the window, outside it, and the cadence it drives.
    {
        Config cc;
        cc.refreshMinutes = 15;
        cc.stormRefreshMinutes = 5;
        CHECK(!stormOutlook(f).active);  // the fixture is overcast all day
        CHECK(refreshMinutesFor(cc, f) == 15);

        Forecast s = f;
        s.current.code = 95;
        StormOutlook now = stormOutlook(s);
        CHECK(now.active && now.now);
        CHECK(refreshMinutesFor(cc, s) == 5);

        s = f;
        s.hourly[2].code = 96;
        StormOutlook soon = stormOutlook(s);
        CHECK(soon.active && !soon.now);
        CHECK(soon.minutes == (int)((s.hourly[2].time - s.time) / 60) && soon.minutes > 60);
        CHECK(refreshMinutesFor(cc, s) == 5);

        s = f;
        s.hourly[0].code = 95;  // inside the hour we're already in
        CHECK(stormOutlook(s).active && stormOutlook(s).minutes == 0);

        s = f;
        s.hourly[6].code = 99;  // six hours out: beyond the 3 h window
        CHECK(!stormOutlook(s).active);
        CHECK(stormOutlook(s, 8).active);
        CHECK(refreshMinutesFor(cc, s) == 15);

        s = f;
        s.hourly[1].code = 65;  // heavy rain is not thunder
        CHECK(!stormOutlook(s).active);

        // Winter hazards speed polling up too, but not light snow or plain rain.
        s = f;
        s.hourly[1].code = 67;  // freezing rain within the window
        CHECK(winterHazardSoon(s) && hazardousWeatherSoon(s) && !stormOutlook(s).active);
        CHECK(refreshMinutesFor(cc, s) == 5);
        s = f;
        s.hourly[1].code = 75;  // heavy snow
        CHECK(refreshMinutesFor(cc, s) == 5);
        s = f;
        s.current.code = 66;  // freezing rain right now
        CHECK(winterHazardSoon(s));
        s = f;
        s.hourly[1].code = 71;  // light snow
        CHECK(!winterHazardSoon(s) && refreshMinutesFor(cc, s) == 15);
        s = f;
        s.hourly[1].code = 63;  // rain
        CHECK(!hazardousWeatherSoon(s));
        s = f;
        s.hourly[6].code = 67;  // beyond the 3 h window
        CHECK(!winterHazardSoon(s) && winterHazardSoon(s, 8));

        cc.stormRefreshMinutes = 30;  // a "storm" interval longer than normal never slows things down
        s = f;
        s.current.code = 95;
        CHECK(refreshMinutesFor(cc, s) == 15);
    }

    // Rain chance for the rest of today: past hours and tomorrow do not count.
    {
        Forecast r;
        r.utcOffsetSeconds = -18000;
        const int64_t midnight = 100 * 86400 - r.utcOffsetSeconds;  // local midnight ending today
        auto at = [&](int hoursBefore, int prob) {
            HourPoint h;
            h.time = midnight - hoursBefore * 3600;
            h.precipProb = prob;
            return h;
        };
        r.time = midnight - 3 * 3600 + 900;  // 21:15
        r.hourly = {at(3, 100), at(2, 10), at(1, 20), at(0, 5), at(-1, 90)};
        CHECK(rainChanceRestOfToday(r) == 20);  // not 100 (ended at 21:00), not 90 (tomorrow)
        r.hourly[3].precipProb = 40;            // 23:00 to midnight is still today
        CHECK(rainChanceRestOfToday(r) == 40);
        r.time = midnight - 900;                // 23:45: only that last hour is left
        CHECK(rainChanceRestOfToday(r) == 40);
        r.hourly.clear();
        CHECK(rainChanceRestOfToday(r) == 0);
    }

    CHECK(std::string(describeCode(0, true).icon) == "clear-day");
    CHECK(std::string(describeCode(0, false).icon) == "clear-night");
    CHECK(std::string(describeCode(63, true).text) == "Rain");
    CHECK(std::string(describeCode(66, true).icon) == "freezing-rain");
    CHECK(std::string(describeCode(56, false).icon) == "freezing-rain");
    CHECK(std::string(describeCode(96, true).icon) == "hail");
    CHECK(std::string(describeCode(99, false).icon) == "hail");
    CHECK(std::string(describeCode(95, true).icon) == "thunder");  // no hail called out for plain thunder
    CHECK(std::string(describeCode(1234, true).text) == "Unknown");

    return checkFailures();
}
