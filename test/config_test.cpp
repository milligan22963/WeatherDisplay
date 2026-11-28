#include <ArduinoJson.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <cmath>

#include "check.h"
#include "ws/config.h"

using namespace ws;

static bool parse(const char* json, Config& c, std::string& err) {
    return parseConfig(json, std::strlen(json), c, err);
}

// Every key path in an object, e.g. "wifi.ssid", "night.start_hour".
static void keyPaths(JsonVariantConst v, const std::string& prefix, std::vector<std::string>& out) {
    for (JsonPairConst kv : v.as<JsonObjectConst>()) {
        std::string path = prefix.empty() ? kv.key().c_str() : prefix + "." + kv.key().c_str();
        if (kv.value().is<JsonObjectConst>()) keyPaths(kv.value(), path, out);
        else out.push_back(path);
    }
}

int main() {
    Config c;
    std::string err;

    // weather.example.json is what new users copy and edit. It must parse, and it must show every
    // setting, so it can't fall behind the code.
    {
        std::ifstream f(std::string(REPO_DIR) + "/weather.example.json");
        std::stringstream ss;
        ss << f.rdbuf();
        std::string example = ss.str();
        CHECK(!example.empty());
        Config parsed;
        CHECK(parse(example.c_str(), parsed, err));

        std::string written = serializeConfig(parsed);  // lists every key the code knows about
        JsonDocument a, b;
        CHECK(!deserializeJson(a, example));
        CHECK(!deserializeJson(b, written));
        std::vector<std::string> inExample, inCode;
        keyPaths(a, "", inExample);
        keyPaths(b, "", inCode);
        for (const std::string& k : inCode)
            CHECK(std::find(inExample.begin(), inExample.end(), k) != inExample.end() || (std::printf("missing from weather.example.json: %s\n", k.c_str()), false));
        for (const std::string& k : inExample)
            CHECK(std::find(inCode.begin(), inCode.end(), k) != inCode.end() || (std::printf("in weather.example.json but not written by the code: %s\n", k.c_str()), false));
    }

    // More locations: optional, validated, round-tripped, and addressable by index.
    {
        const char* base = R"({"wifi":{"ssid":"home"},"location":{"lat":40.71,"lon":-74.01,"name":"Home"})";
        Config m;
        CHECK(parse((std::string(base) + "}").c_str(), m, err));
        CHECK(m.moreLocations.empty() && locationCount(m) == 1);
        std::string two = std::string(base) +
            R"(,"more_locations":[{"name":"Tokyo","lat":35.6762,"lon":139.6503},{"name":"Sydney","lat":-33.87,"lon":151.21}]})";
        CHECK(parse(two.c_str(), m, err));
        CHECK(locationCount(m) == 3);
        CHECK(locationName(m, 0) == "Home" && locationName(m, 1) == "Tokyo" && locationName(m, 2) == "Sydney");
        Config t = atLocation(m, 1);
        CHECK_NEAR(t.lat, 35.6762, 1e-3);
        CHECK_NEAR(t.lon, 139.6503, 1e-3);
        CHECK(t.place == "Tokyo" && t.ssid == "home");  // everything else is unchanged
        CHECK_NEAR(atLocation(m, 0).lat, 40.71, 1e-3);
        CHECK_NEAR(atLocation(m, 9).lat, 40.71, 1e-3);  // out of range gives home
        Config round;
        CHECK(parse(serializeConfig(m).c_str(), round, err));
        CHECK(round.moreLocations.size() == 2 && round.moreLocations[1].name == "Sydney");
        Config unnamed = m;
        unnamed.place.clear();
        CHECK(locationName(unnamed, 0) == "Weather");

        // Each way an entry can be wrong is refused with a message that says where.
        CHECK(!parse((std::string(base) + R"(,"more_locations":[{"lat":1,"lon":2}]})").c_str(), m, err) && err.find("more_locations") != std::string::npos);
        CHECK(!parse((std::string(base) + R"(,"more_locations":[{"name":"X","lat":1}]})").c_str(), m, err));
        CHECK(!parse((std::string(base) + R"(,"more_locations":[{"name":"X","lat":95,"lon":2}]})").c_str(), m, err));
        CHECK(!parse((std::string(base) + R"(,"more_locations":[{"name":"","lat":1,"lon":2}]})").c_str(), m, err));
        CHECK(!parse((std::string(base) + R"(,"more_locations":"Tokyo"})").c_str(), m, err));
        std::string many = std::string(base) + R"(,"more_locations":[)";
        for (int i = 0; i < 7; i++) many += std::string(i ? "," : "") + R"({"name":"P","lat":1,"lon":2})";
        many += "]}";
        CHECK(!parse(many.c_str(), m, err) && err.find("too many") != std::string::npos);
    }

    // A weather.json from when the brightness pot existed still loads: unknown keys are ignored.
    CHECK(parse(R"({"wifi":{"ssid":"home"},"location":{"lat":40.71,"lon":-74.01},"brightness_pot":true})", c, err));

    // Minimal file: defaults fill in everything but wifi and location.
    CHECK(parse(R"({"wifi":{"ssid":"home","password":"hunter22!"},"location":{"lat":40.71,"lon":-74.01}})", c, err));
    CHECK(c.ssid == "home");
    CHECK(!c.metric);
    CHECK(c.refreshMinutes == 15 && c.stormRefreshMinutes == 5);
    CHECK(c.nightStartHour == 22 && c.nightEndHour == 6);
    CHECK(c.presenceMm == 1000);
    CHECK(c.indoorOffsetC == 0 && !c.clock24);

    // Round trip through the tool's serializer.
    Config in;
    in.ssid = "cafe wifi";
    in.password = "";
    in.lat = -33.8688;
    in.lon = 151.2093;
    in.place = "Sydney";
    in.metric = true;
    in.refreshMinutes = 30;
    in.stormRefreshMinutes = 10;
    in.nightStartHour = 23;
    in.nightEndHour = 5;
    in.minBrightness = 5;
    in.maxBrightness = 80;
    in.presenceMm = 700;
    in.indoorOffsetC = -1.5;
    in.rotate180 = true;
    in.iconSet = "outline";
    in.nwsAlerts = true;
    in.nwsContact = "afmsoftware.com";
    in.alertSound = true;
    in.clock24 = true;
    std::string text = serializeConfig(in);
    Config back;
    CHECK(parseConfig(text.data(), text.size(), back, err));
    CHECK(back.ssid == in.ssid && back.password.empty() && back.place == "Sydney");
    CHECK_NEAR(back.lat, in.lat, 1e-4);  // ArduinoJson parses at float precision
    CHECK_NEAR(back.lon, in.lon, 1e-4);
    CHECK(back.metric && back.refreshMinutes == 30 && back.stormRefreshMinutes == 10 && back.nightStartHour == 23 && back.nightEndHour == 5);
    CHECK(back.minBrightness == 5 && back.maxBrightness == 80 && back.presenceMm == 700);
    CHECK(back.rotate180 && back.clock24);
    CHECK_NEAR(back.indoorOffsetC, -1.5, 1e-6);
    CHECK(back.nwsAlerts && back.alertSound && back.nwsContact == "afmsoftware.com");
    CHECK(back.iconSet == "outline");
    CHECK(!c.nwsAlerts && !c.alertSound && c.nwsContact.empty());  // opt-in features default off
    CHECK(c.iconSet == "classic");

    // The indoor trim is bounded: a typo like 20 would show a plainly wrong room temperature.
    {
        Config t = in;
        t.indoorOffsetC = 10;
        CHECK(validateConfig(t, err));
        t.indoorOffsetC = 10.5;
        CHECK(!validateConfig(t, err));
        t.indoorOffsetC = -10.5;
        CHECK(!validateConfig(t, err));
        t.indoorOffsetC = std::nan("");
        CHECK(!validateConfig(t, err));
    }
    CHECK(!c.rotate180);  // defaults from the minimal file parsed above

    // Rejections, each with a message the person editing the file can act on.
    CHECK(!parse("not json", c, err));
    CHECK(!parse(R"({"wifi":{"ssid":"x"}})", c, err) && err.find("lat") != std::string::npos);
    CHECK(!parse(R"({"wifi":{"ssid":""},"location":{"lat":1,"lon":1}})", c, err) && err.find("ssid") != std::string::npos);
    CHECK(!parse(R"({"wifi":{"ssid":"x","password":"short"},"location":{"lat":1,"lon":1}})", c, err) &&
          err.find("password") != std::string::npos);
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":91,"lon":1}})", c, err));
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"units":"kelvin"})", c, err));
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"refresh_minutes":1})", c, err));
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"storm_refresh_minutes":2})", c, err) &&
          err.find("storm") != std::string::npos);
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"nws_contact":"a\r\nX-Evil: 1"})", c, err) &&
          err.find("control") != std::string::npos);  // would split the HTTP header
    for (const char* bad : {"../etc", "Flat", "a/b", "", "has space", "waytoolongiconsetnamefortheclassicfolder"}) {
        std::string doc = std::string(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"icon_set":")") + bad + "\"}";
        CHECK(!parse(doc.c_str(), c, err) && err.find("icon_set") != std::string::npos);
    }
    CHECK(validIconSetName("classic") && validIconSetName("flat-2") && validIconSetName("my_set"));
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"brightness":{"min":90,"max":10}})", c, err));
    CHECK(!parse(R"({"wifi":{"ssid":"x"},"location":{"lat":1,"lon":1},"night":{"start_hour":24}})", c, err));

    return checkFailures();
}
