#pragma once

#include <ArduinoJson.h>

#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

#include "ws/config.h"

namespace ws {

// National Weather Service active alerts for the configured point (US only). One request to
// api.weather.gov, streamed through a filter: a single real alert is 7-12 KB (long text plus
// a polygon), far too much to buffer on a board with no PSRAM, and only two fields are used.

enum class Severity { Unknown, Minor, Moderate, Severe, Extreme };

struct Alert {
    std::string event;      // "Severe Thunderstorm Warning"
    Severity severity = Severity::Unknown;
};

// One line of the list that opens when the alert bar is tapped.
struct AlertEntry {
    std::string text;       // the event as the NWS names it: "Severe Thunderstorm Warning"
    bool warning = false;   // red; watches are amber

    bool operator==(const AlertEntry& o) const { return text == o.text && warning == o.warning; }
};

// The most alerts the list shows; the screen has room for this many rows.
constexpr int kAlertListMax = 6;

// What the screens show: the most urgent alert worth interrupting for.
struct AlertBanner {
    bool active = false;
    bool warning = false;   // warning (red) as opposed to watch (amber)
    std::string text;       // "SEVERE THUNDERSTORM WARNING", "+1" appended when others are active
    std::vector<AlertEntry> items;  // every alert worth a banner, most urgent first, at most kAlertListMax
    int hidden = 0;                 // how many more there were than items holds

    bool operator==(const AlertBanner& o) const {
        return active == o.active && warning == o.warning && text == o.text && items == o.items && hidden == o.hidden;
    }
    bool operator!=(const AlertBanner& o) const { return !(*this == o); }
};

constexpr const char* kAlertsHost = "api.weather.gov";

// Path and query for kAlertsHost.
std::string buildAlertsQuery(const Config& c);

// User-Agent for the request. The NWS asks clients to identify themselves, so the contact
// string comes from the config rather than the source.
std::string alertsUserAgent(const Config& c);

// Higher is more urgent; 0 means not worth a banner (advisories, statements, long river
// flood warnings, ...). Tornado and severe-thunderstorm warnings and watches (hail of an inch
// or more is a severe-thunderstorm warning), flash floods, ice storm / blizzard / winter storm
// warnings and the winter storm watch, and anything the NWS rates Extreme.
int alertPriority(const Alert& a);

AlertBanner pickBanner(const std::vector<Alert>& alerts);

// Minutes until the next poll: faster while a storm is forecast or a banner is up.
int alertRefreshMinutes(bool stormActive, bool bannerActive);

// Whether a banner that has just arrived should sound the alert tone: sound is on, it is a warning (the red
// bar, not a watch), it differs from the banner already showing, and it is not the quiet night hours (the
// phones wake the household then). localHour < 0 means the time is not known, which never silences it.
bool shouldBeep(const AlertBanner& next, const AlertBanner& current, bool soundOn, int localHour, int nightStartHour,
                int nightEndHour);

// Parses an alerts response from anything ArduinoJson can read: a buffer, std::istream, or an
// Arduino Stream (the firmware passes the HTTP stream so nothing is buffered). Only each
// feature's event and severity are kept.
template <typename Input>
bool parseAlertsFrom(Input&& in, std::vector<Alert>& out, std::string& err) {
    JsonDocument filter;
    filter["features"][0]["properties"]["event"] = true;
    filter["features"][0]["properties"]["severity"] = true;
    filter["status"] = true;  // error bodies are {"title":..., "status":404, "detail":...}
    filter["detail"] = true;

    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, in, DeserializationOption::Filter(filter));
    if (e) {
        err = std::string("alerts are not valid JSON: ") + e.c_str();
        return false;
    }
    if (!doc["features"].is<JsonArray>()) {
        err = std::string("NWS: ") + (doc["detail"] | "unexpected response");
        return false;
    }

    out.clear();
    for (JsonObject p : doc["features"].as<JsonArray>()) {
        JsonObject props = p["properties"];
        Alert a;
        a.event = props["event"] | "";
        std::string s = props["severity"] | "";
        a.severity = s == "Extreme" ? Severity::Extreme
                   : s == "Severe" ? Severity::Severe
                   : s == "Moderate" ? Severity::Moderate
                   : s == "Minor" ? Severity::Minor
                   : Severity::Unknown;
        if (!a.event.empty()) out.push_back(a);
    }
    return true;
}

bool parseAlerts(const char* json, size_t len, std::vector<Alert>& out, std::string& err);

}  // namespace ws
