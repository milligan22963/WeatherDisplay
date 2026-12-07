#include "ws/weather.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdio>

namespace ws {

std::string buildForecastQuery(const Config& c) {
    char buf[640];
    snprintf(buf, sizeof(buf),
             "/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,wind_speed_10m"
             "&hourly=temperature_2m,precipitation_probability,weather_code"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
             "&temperature_unit=%s&wind_speed_unit=%s"
             "&timezone=auto&timeformat=unixtime&forecast_hours=24&forecast_days=7",
             c.lat, c.lon, c.metric ? "celsius" : "fahrenheit", c.metric ? "kmh" : "mph");
    return buf;
}

bool parseForecast(const char* json, size_t len, Forecast& out, std::string& err) {
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, json, len);
    if (e) {
        err = std::string("forecast is not valid JSON: ") + e.c_str();
        return false;
    }
    if (doc["error"] | false) {
        err = std::string("Open-Meteo: ") + (doc["reason"] | "unknown error");
        return false;
    }

    JsonObjectConst cur = doc["current"];
    JsonObjectConst hourly = doc["hourly"];
    JsonObjectConst daily = doc["daily"];
    if (cur.isNull() || hourly.isNull() || daily.isNull() || !doc["utc_offset_seconds"].is<int>()) {
        err = "forecast is missing current/hourly/daily/utc_offset_seconds";
        return false;
    }

    Forecast f;
    f.utcOffsetSeconds = doc["utc_offset_seconds"];
    f.time = cur["time"] | (int64_t)0;
    f.current.temp = cur["temperature_2m"] | 0.0;
    f.current.feelsLike = cur["apparent_temperature"] | 0.0;
    f.current.humidity = cur["relative_humidity_2m"] | 0.0;
    f.current.windSpeed = cur["wind_speed_10m"] | 0.0;
    f.current.code = cur["weather_code"] | 0;
    f.current.isDay = (cur["is_day"] | 1) != 0;

    // The arrays are parallel; null entries (precip probability past the model
    // horizon) read as 0.
    JsonArrayConst ht = hourly["time"], htemp = hourly["temperature_2m"],
                   hprob = hourly["precipitation_probability"], hcode = hourly["weather_code"];
    for (size_t i = 0; i < ht.size(); i++) {
        HourPoint p;
        p.time = ht[i] | (int64_t)0;
        p.temp = htemp[i] | 0.0;
        p.precipProb = hprob[i] | 0;
        p.code = hcode[i] | 0;
        f.hourly.push_back(p);
    }

    JsonArrayConst dt = daily["time"], dhi = daily["temperature_2m_max"],
                   dlo = daily["temperature_2m_min"], dprob = daily["precipitation_probability_max"],
                   dcode = daily["weather_code"], drise = daily["sunrise"], dset = daily["sunset"];
    for (size_t i = 0; i < dt.size(); i++) {
        DayPoint p;
        p.time = dt[i] | (int64_t)0;
        p.high = dhi[i] | 0.0;
        p.low = dlo[i] | 0.0;
        p.precipProb = dprob[i] | 0;
        p.code = dcode[i] | 0;
        p.sunrise = drise[i] | (int64_t)0;  // 0 when absent (polar day/night, or an older response)
        p.sunset = dset[i] | (int64_t)0;
        f.daily.push_back(p);
    }

    if (f.hourly.empty() || f.daily.empty()) {
        err = "forecast has no hourly or daily points";
        return false;
    }
    out = f;
    return true;
}

int rainChanceRestOfToday(const Forecast& f) {
    auto day = [&](int64_t t) { return (t + f.utcOffsetSeconds) / 86400; };
    int highest = 0;
    for (const HourPoint& h : f.hourly) {
        if (h.time <= f.time) continue;
        if (day(h.time - 1) != day(f.time)) break;
        highest = std::max(highest, h.precipProb);
    }
    return highest;
}

StormOutlook stormOutlook(const Forecast& f, int windowHours) {
    auto thunder = [](int code) { return code >= 95 && code <= 99; };
    StormOutlook o;
    if (thunder(f.current.code)) {
        o.active = true;
        o.now = true;
        return o;
    }
    int64_t horizon = f.time + (int64_t)windowHours * 3600;
    for (const HourPoint& h : f.hourly) {
        if (h.time > horizon) break;
        if (!thunder(h.code)) continue;
        o.active = true;
        o.minutes = h.time <= f.time ? 0 : (int)((h.time - f.time) / 60);
        return o;
    }
    return o;
}

bool winterHazardSoon(const Forecast& f, int windowHours) {
    // Freezing drizzle/rain (56, 57, 66, 67), heavy snow (75) and heavy snow showers (86). Light
    // snow is not worth the faster polling.
    auto hazard = [](int code) { return code == 56 || code == 57 || code == 66 || code == 67 || code == 75 || code == 86; };
    if (hazard(f.current.code)) return true;
    int64_t horizon = f.time + (int64_t)windowHours * 3600;
    for (const HourPoint& h : f.hourly) {
        if (h.time > horizon) break;
        if (hazard(h.code)) return true;
    }
    return false;
}

bool hazardousWeatherSoon(const Forecast& f) {
    return stormOutlook(f).active || winterHazardSoon(f);
}

int refreshMinutesFor(const Config& c, const Forecast& f) {
    return hazardousWeatherSoon(f) ? std::min(c.stormRefreshMinutes, c.refreshMinutes) : c.refreshMinutes;
}

int localHour(int64_t utcSeconds, int utcOffsetSeconds) {
    int64_t local = utcSeconds + utcOffsetSeconds;
    return (int)(((local % 86400) + 86400) % 86400 / 3600);
}

int localWeekday(int64_t utcSeconds, int utcOffsetSeconds) {
    int64_t days = (utcSeconds + utcOffsetSeconds) / 86400;  // 1970-01-01 was a Thursday
    return (int)(((days + 4) % 7 + 7) % 7);
}

int daylightSeconds(const DayPoint& d) {
    return d.sunrise > 0 && d.sunset > d.sunrise ? (int)(d.sunset - d.sunrise) : 0;
}

SunEvent nextSunEvent(const Forecast& f, int64_t now) {
    SunEvent e;
    for (const DayPoint& d : f.daily) {
        if (d.sunrise > 0 && d.sunrise >= now) { e.valid = e.rising = true; e.time = d.sunrise; return e; }
        if (d.sunset > 0 && d.sunset >= now) { e.valid = true; e.time = d.sunset; return e; }
    }
    return e;
}

Condition describeCode(int code, bool isDay) {
    switch (code) {
        case 0:  return {"Clear", isDay ? "clear-day" : "clear-night"};
        case 1:  return {"Mainly clear", isDay ? "clear-day" : "clear-night"};
        case 2:  return {"Partly cloudy", isDay ? "partly-day" : "partly-night"};
        case 3:  return {"Overcast", "cloudy"};
        case 45: return {"Fog", "fog"};
        case 48: return {"Rime fog", "fog"};
        case 51: return {"Light drizzle", "drizzle"};
        case 53: return {"Drizzle", "drizzle"};
        case 55: return {"Heavy drizzle", "drizzle"};
        case 56:
        case 57: return {"Freezing drizzle", "freezing-rain"};
        case 61: return {"Light rain", "rain"};
        case 63: return {"Rain", "rain"};
        case 65: return {"Heavy rain", "rain"};
        case 66:
        case 67: return {"Freezing rain", "freezing-rain"};
        case 71: return {"Light snow", "snow"};
        case 73: return {"Snow", "snow"};
        case 75: return {"Heavy snow", "snow"};
        case 77: return {"Snow grains", "snow"};
        case 80: return {"Light showers", "rain"};
        case 81: return {"Showers", "rain"};
        case 82: return {"Heavy showers", "rain"};
        case 85:
        case 86: return {"Snow showers", "snow"};
        case 95: return {"Thunderstorm", "thunder"};
        case 96:
        case 99: return {"Thunderstorm, hail", "hail"};
        default: return {"Unknown", "cloudy"};
    }
}

}  // namespace ws
