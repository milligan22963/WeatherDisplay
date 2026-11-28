#include "ws/settings.h"

#include <ArduinoJson.h>

namespace ws {

std::string serializeSettings(const Config& c) {
    JsonDocument doc;
    doc["units"] = c.metric ? "metric" : "imperial";
    doc["alert_sound"] = c.alertSound;
    doc["clock_24h"] = c.clock24;
    doc["icon_set"] = c.iconSet;
    doc["night"]["start_hour"] = c.nightStartHour;
    doc["night"]["end_hour"] = c.nightEndHour;
    doc["brightness"]["min"] = c.minBrightness;
    doc["brightness"]["max"] = c.maxBrightness;

    std::string out;
    serializeJsonPretty(doc, out);
    out += "\n";
    return out;
}

bool applySettings(Config& c, const char* json, size_t len, std::string& err) {
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, json, len);
    if (e) {
        err = std::string("settings.json is not valid JSON: ") + e.c_str();
        return false;
    }

    Config t = c;  // work on a copy so a bad overlay changes nothing
    if (!doc["units"].isNull()) {
        std::string u = doc["units"] | "";
        if (u != "imperial" && u != "metric") {
            err = "units must be \"imperial\" or \"metric\"";
            return false;
        }
        t.metric = (u == "metric");
    }
    if (doc["alert_sound"].is<bool>()) t.alertSound = doc["alert_sound"];
    if (doc["clock_24h"].is<bool>()) t.clock24 = doc["clock_24h"];
    if (doc["icon_set"].is<const char*>()) t.iconSet = doc["icon_set"].as<const char*>();
    if (doc["night"]["start_hour"].is<int>()) t.nightStartHour = doc["night"]["start_hour"];
    if (doc["night"]["end_hour"].is<int>()) t.nightEndHour = doc["night"]["end_hour"];
    if (doc["brightness"]["min"].is<int>()) t.minBrightness = doc["brightness"]["min"];
    if (doc["brightness"]["max"].is<int>()) t.maxBrightness = doc["brightness"]["max"];

    if (!validateConfig(t, err)) return false;
    c = t;
    return true;
}

}  // namespace ws
