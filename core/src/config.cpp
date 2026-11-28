#include "ws/config.h"

#include <ArduinoJson.h>

namespace ws {

bool validIconSetName(const std::string& name) {
    if (name.empty() || name.size() > 24) return false;
    for (char ch : name)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')) return false;
    return true;
}

bool validateConfig(const Config& c, std::string& err) {
    if (!validIconSetName(c.iconSet)) {
        err = "icon_set must be 1-24 characters from a-z, 0-9, - and _";
        return false;
    }
    if (c.ssid.empty() || c.ssid.size() > 32) {
        err = "wifi.ssid must be 1-32 bytes";
        return false;
    }
    if (!c.password.empty() && (c.password.size() < 8 || c.password.size() > 63)) {
        err = "wifi.password must be empty (open network) or 8-63 characters";
        return false;
    }
    if (c.lat < -90 || c.lat > 90 || c.lon < -180 || c.lon > 180) {
        err = "location.lat/lon out of range";
        return false;
    }
    if (c.moreLocations.size() > kMaxMoreLocations) {
        err = "more_locations has too many entries (at most 6)";
        return false;
    }
    for (const Location& l : c.moreLocations) {
        if (l.name.empty() || l.name.size() > 40) {
            err = "each more_locations entry needs a name of 1-40 characters";
            return false;
        }
        if (l.lat < -90 || l.lat > 90 || l.lon < -180 || l.lon > 180) {
            err = "more_locations lat/lon out of range";
            return false;
        }
    }
    if (c.refreshMinutes < 5 || c.refreshMinutes > 1440) {
        err = "refresh_minutes must be 5-1440";
        return false;
    }
    if (c.stormRefreshMinutes < 5 || c.stormRefreshMinutes > 1440) {
        err = "storm_refresh_minutes must be 5-1440";
        return false;
    }
    if (c.nwsContact.size() > 100) {
        err = "nws_contact must be at most 100 characters";
        return false;
    }
    for (char ch : c.nwsContact) {
        // The contact goes into an HTTP header, so no control characters (CR/LF would split it).
        if ((unsigned char)ch < 0x20 || ch == 0x7F) {
            err = "nws_contact must not contain control characters";
            return false;
        }
    }
    if (c.nightStartHour < 0 || c.nightStartHour > 23 || c.nightEndHour < 0 || c.nightEndHour > 23) {
        err = "night hours must be 0-23";
        return false;
    }
    if (c.minBrightness < 0 || c.maxBrightness > 100 || c.minBrightness > c.maxBrightness) {
        err = "brightness must satisfy 0 <= min <= max <= 100";
        return false;
    }
    if (c.presenceMm < 100 || c.presenceMm > 2000) {
        err = "presence_mm must be 100-2000";
        return false;
    }
    if (!(c.indoorOffsetC >= -10 && c.indoorOffsetC <= 10)) {  // also rejects NaN
        err = "indoor_temp_offset_c must be -10 to 10";
        return false;
    }
    return true;
}

int locationCount(const Config& c) { return 1 + (int)c.moreLocations.size(); }

std::string locationName(const Config& c, int index) {
    if (index > 0 && index <= (int)c.moreLocations.size()) return c.moreLocations[index - 1].name;
    return c.place.empty() ? "Weather" : c.place;
}

Config atLocation(const Config& c, int index) {
    Config v = c;
    if (index > 0 && index <= (int)c.moreLocations.size()) {
        v.lat = c.moreLocations[index - 1].lat;
        v.lon = c.moreLocations[index - 1].lon;
        v.place = c.moreLocations[index - 1].name;
    }
    return v;
}

bool parseConfig(const char* json, size_t len, Config& out, std::string& err) {
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, json, len);
    if (e) {
        err = std::string("weather.json is not valid JSON: ") + e.c_str();
        return false;
    }

    Config c;
    c.ssid = doc["wifi"]["ssid"] | "";
    c.password = doc["wifi"]["password"] | "";
    if (!doc["location"]["lat"].is<double>() || !doc["location"]["lon"].is<double>()) {
        err = "location.lat and location.lon are required";
        return false;
    }
    c.lat = doc["location"]["lat"].as<double>();
    c.lon = doc["location"]["lon"].as<double>();
    c.place = doc["location"]["name"] | "";

    if (!doc["more_locations"].isNull()) {
        if (!doc["more_locations"].is<JsonArrayConst>()) {
            err = "more_locations must be a list";
            return false;
        }
        for (JsonObjectConst l : doc["more_locations"].as<JsonArrayConst>()) {
            if (l.isNull() || !l["lat"].is<double>() || !l["lon"].is<double>() || !l["name"].is<const char*>()) {
                err = "each more_locations entry needs name, lat and lon";
                return false;
            }
            Location loc;
            loc.name = l["name"].as<const char*>();
            loc.lat = l["lat"].as<double>();
            loc.lon = l["lon"].as<double>();
            c.moreLocations.push_back(loc);
        }
    }

    const char* units = doc["units"] | "imperial";
    std::string u = units;
    if (u != "imperial" && u != "metric") {
        err = "units must be \"imperial\" or \"metric\"";
        return false;
    }
    c.metric = (u == "metric");

    c.refreshMinutes = doc["refresh_minutes"] | c.refreshMinutes;
    c.stormRefreshMinutes = doc["storm_refresh_minutes"] | c.stormRefreshMinutes;
    c.nightStartHour = doc["night"]["start_hour"] | c.nightStartHour;
    c.nightEndHour = doc["night"]["end_hour"] | c.nightEndHour;
    c.minBrightness = doc["brightness"]["min"] | c.minBrightness;
    c.maxBrightness = doc["brightness"]["max"] | c.maxBrightness;
    c.presenceMm = doc["presence_mm"] | c.presenceMm;
    c.indoorOffsetC = doc["indoor_temp_offset_c"] | c.indoorOffsetC;
    c.nwsAlerts = doc["nws_alerts"] | c.nwsAlerts;
    c.nwsContact = doc["nws_contact"] | "";
    c.alertSound = doc["alert_sound"] | c.alertSound;
    c.clock24 = doc["clock_24h"] | c.clock24;
    c.iconSet = doc["icon_set"] | c.iconSet.c_str();
    c.rotate180 = doc["rotate180"] | c.rotate180;

    if (!validateConfig(c, err)) return false;
    out = c;
    return true;
}

std::string serializeConfig(const Config& c) {
    JsonDocument doc;
    doc["wifi"]["ssid"] = c.ssid;
    doc["wifi"]["password"] = c.password;
    doc["location"]["lat"] = c.lat;
    doc["location"]["lon"] = c.lon;
    if (!c.place.empty()) doc["location"]["name"] = c.place;
    if (!c.moreLocations.empty()) {
        JsonArray more = doc["more_locations"].to<JsonArray>();
        for (const Location& l : c.moreLocations) {
            JsonObject o = more.add<JsonObject>();
            o["name"] = l.name;
            o["lat"] = l.lat;
            o["lon"] = l.lon;
        }
    }
    doc["units"] = c.metric ? "metric" : "imperial";
    doc["refresh_minutes"] = c.refreshMinutes;
    doc["storm_refresh_minutes"] = c.stormRefreshMinutes;
    doc["night"]["start_hour"] = c.nightStartHour;
    doc["night"]["end_hour"] = c.nightEndHour;
    doc["brightness"]["min"] = c.minBrightness;
    doc["brightness"]["max"] = c.maxBrightness;
    doc["presence_mm"] = c.presenceMm;
    doc["indoor_temp_offset_c"] = c.indoorOffsetC;
    doc["nws_alerts"] = c.nwsAlerts;
    if (!c.nwsContact.empty()) doc["nws_contact"] = c.nwsContact;
    doc["alert_sound"] = c.alertSound;
    doc["clock_24h"] = c.clock24;
    doc["icon_set"] = c.iconSet;
    doc["rotate180"] = c.rotate180;

    std::string out;
    serializeJsonPretty(doc, out);
    out += "\n";
    return out;
}

}  // namespace ws
