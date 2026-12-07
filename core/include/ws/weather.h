#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ws/config.h"

namespace ws {

struct Current {
    double temp = 0;
    double feelsLike = 0;
    double humidity = 0;    // percent
    double windSpeed = 0;   // mph or km/h, per Config::metric
    int code = 0;           // WMO weather code
    bool isDay = true;
};

struct HourPoint {
    int64_t time = 0;       // unix seconds, UTC
    double temp = 0;
    int precipProb = 0;     // percent
    int code = 0;
};

struct DayPoint {
    int64_t time = 0;       // unix seconds, UTC, midnight local
    double high = 0;
    double low = 0;
    int precipProb = 0;     // percent, max for the day
    int code = 0;
    int64_t sunrise = 0;    // unix seconds UTC; 0 = none that day
    int64_t sunset = 0;
};

struct Forecast {
    int64_t time = 0;       // observation time, unix seconds UTC
    int utcOffsetSeconds = 0;
    Current current;
    std::vector<HourPoint> hourly;  // starts at the current hour
    std::vector<DayPoint> daily;    // starts today
};

// Path and query for api.open-meteo.com. Host is left to the HTTP layer.
std::string buildForecastQuery(const Config& c);

// Parses the response to buildForecastQuery(). Open-Meteo reports failures as
// {"error":true,"reason":...} with a non-200 status; that body is handled too.
bool parseForecast(const char* json, size_t len, Forecast& out, std::string& err);

// Hour of day (0-23) in the forecast's local time for a UTC unix time.
int localHour(int64_t utcSeconds, int utcOffsetSeconds);

// Local weekday, 0 = Sunday.
int localWeekday(int64_t utcSeconds, int utcOffsetSeconds);

// Highest hourly rain chance from now to local midnight. Open-Meteo's hourly probability covers the
// hour before its timestamp, so hours already over do not count and the midnight entry does.
int rainChanceRestOfToday(const Forecast& f);

// Thunder in the current conditions or the next few hours of the hourly forecast.
struct StormOutlook {
    bool active = false;
    bool now = false;       // thunder in the current conditions
    int minutes = 0;        // otherwise: until the hour it appears (0 = already within this hour)
};

StormOutlook stormOutlook(const Forecast& f, int windowHours = 3);

// Freezing rain/drizzle or heavy snow in the current conditions or the next few hours.
bool winterHazardSoon(const Forecast& f, int windowHours = 3);

// Thunder or a winter hazard: the weather worth polling faster for.
bool hazardousWeatherSoon(const Forecast& f);

// How long to wait before the next fetch: the normal interval, or the shorter storm one while
// hazardousWeatherSoon() is true.
int refreshMinutesFor(const Config& c, const Forecast& f);

// Seconds between sunrise and sunset, or 0 when either is missing (polar day/night).
int daylightSeconds(const DayPoint& d);

// The next sunrise or sunset at or after `now` (unix seconds UTC), looking through the daily
// points. valid is false when the data has none (polar regions, or the end of the forecast).
struct SunEvent {
    bool valid = false;
    bool rising = false;    // true = sunrise
    int64_t time = 0;
};

SunEvent nextSunEvent(const Forecast& f, int64_t now);

struct Condition {
    const char* text;   // "Light rain"
    const char* icon;   // asset stem on the SD card, e.g. "rain" -> /icons/rain.png
};

Condition describeCode(int wmoCode, bool isDay);

}  // namespace ws
