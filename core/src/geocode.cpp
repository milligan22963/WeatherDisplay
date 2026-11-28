#include "ws/geocode.h"

#include <ArduinoJson.h>

#include <cstdio>

namespace ws {

std::string describePlace(const Place& p) {
    std::string s = p.name;
    if (!p.county.empty() && p.county != p.name) s += " (" + p.county + ")";
    for (const std::string* part : {&p.region, &p.country}) {
        if (part->empty()) continue;
        if (!s.empty()) s += ", ";
        s += *part;
    }
    return s;
}

std::string percentEncode(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                          c == '-' || c == '_' || c == '.' || c == '~';
        if (unreserved) {
            out += (char)c;
        } else {
            char buf[4];
            snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::string geocodeUrl(const std::string& query, int count) {
    return "https://geocoding-api.open-meteo.com/v1/search?name=" + percentEncode(query) +
           "&count=" + std::to_string(count) + "&language=en&format=json";
}

static bool validCoordinates(double lat, double lon) {
    return lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180;
}

bool parseGeocode(const char* json, size_t len, std::vector<Place>& out, std::string& err) {
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, json, len);
    if (e) {
        err = std::string("not valid JSON: ") + e.c_str();
        return false;
    }
    if (doc["error"] | false) {
        err = std::string("geocoding service: ") + (doc["reason"] | "unknown error");
        return false;
    }
    out.clear();
    for (JsonObject r : doc["results"].as<JsonArray>()) {
        if (!r["latitude"].is<double>() || !r["longitude"].is<double>()) continue;
        Place p;
        p.name = r["name"] | "";
        p.county = r["admin2"] | "";
        p.region = r["admin1"] | "";
        p.country = r["country_code"] | "";
        p.lat = r["latitude"];
        p.lon = r["longitude"];
        if (!p.name.empty() && validCoordinates(p.lat, p.lon)) out.push_back(p);
    }
    return true;
}

bool parseIpLocation(const char* json, size_t len, Place& out, std::string& err) {
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, json, len);
    if (e) {
        err = std::string("not valid JSON: ") + e.c_str();
        return false;
    }
    Place p;
    if (doc["success"].is<bool>() && !doc["success"].as<bool>()) {
        err = std::string("lookup failed: ") + (doc["message"] | "unknown error");
        return false;
    }
    if (doc["latitude"].is<double>() && doc["longitude"].is<double>()) {  // ipwho.is
        p.lat = doc["latitude"];
        p.lon = doc["longitude"];
        p.country = doc["country_code"] | "";
    } else if (doc["loc"].is<const char*>()) {  // ipinfo.io: "37.4056,-122.0775"
        if (sscanf(doc["loc"].as<const char*>(), "%lf,%lf", &p.lat, &p.lon) != 2) {
            err = "unrecognised location format";
            return false;
        }
        p.country = doc["country"] | "";
    } else {
        err = "unrecognised response";
        return false;
    }
    if (!validCoordinates(p.lat, p.lon)) {
        err = "coordinates out of range";
        return false;
    }
    p.name = doc["city"] | "";
    p.region = doc["region"] | "";
    out = p;
    return true;
}

}  // namespace ws
