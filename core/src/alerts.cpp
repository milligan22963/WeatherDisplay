#include "ws/alerts.h"

#include <algorithm>
#include <cstdio>

#include "ws/power.h"

namespace ws {

std::string buildAlertsQuery(const Config& c) {
    char buf[96];
    snprintf(buf, sizeof(buf), "/alerts/active?point=%.4f,%.4f&status=actual", c.lat, c.lon);
    return buf;
}

std::string alertsUserAgent(const Config& c) {
    return c.nwsContact.empty() ? "WeatherScreen" : "WeatherScreen (" + c.nwsContact + ")";
}

int alertPriority(const Alert& a) {
    const std::string& e = a.event;
    if (e == "Tornado Warning") return 100;
    if (e == "Severe Thunderstorm Warning") return 90;
    if (e == "Ice Storm Warning" || e == "Blizzard Warning") return 85;
    if (e == "Flash Flood Warning") return 80;
    if (e == "Winter Storm Warning") return 75;
    if (a.severity == Severity::Extreme) return 70;
    if (e == "Tornado Watch") return 60;
    if (e == "Severe Thunderstorm Watch") return 50;
    if (e == "Winter Storm Watch") return 45;
    if (e == "Flood Watch") return 40;  // flooding possible; river Flood Warnings last days and stay ignored
    return 0;
}

AlertBanner pickBanner(const std::vector<Alert>& alerts) {
    const Alert* best = nullptr;
    int bestPriority = 0, count = 0;
    for (const Alert& a : alerts) {
        int p = alertPriority(a);
        if (p == 0) continue;
        count++;
        if (p > bestPriority) {
            best = &a;
            bestPriority = p;
        }
    }
    AlertBanner b;
    if (!best) return b;

    b.active = true;
    bool endsInWarning = best->event.size() >= 7 && best->event.compare(best->event.size() - 7, 7, "Warning") == 0;
    b.warning = endsInWarning || best->severity == Severity::Extreme;
    for (char ch : best->event) b.text += (char)std::toupper((unsigned char)ch);
    if (count > 1) b.text += " +" + std::to_string(count - 1);
    return b;
}

bool shouldBeep(const AlertBanner& next, const AlertBanner& current, bool soundOn, int localHour, int nightStartHour,
                int nightEndHour) {
    if (!soundOn || !next.active || !next.warning || next.text == current.text) return false;
    bool night = localHour >= 0 && PowerPolicy::isNight(localHour, nightStartHour, nightEndHour);
    return !night;
}

int alertRefreshMinutes(bool stormActive, bool bannerActive) {
    return (stormActive || bannerActive) ? 2 : 5;
}

bool parseAlerts(const char* json, size_t len, std::vector<Alert>& out, std::string& err) {
    std::string text(json, len);
    return parseAlertsFrom(text, out, err);
}

}  // namespace ws
