#include <cstring>
#include <string>

#include "check.h"
#include "ws/settings.h"

using namespace ws;

static bool apply(Config& c, const char* json, std::string& err) {
    return applySettings(c, json, std::strlen(json), err);
}

static Config base() {
    Config c;
    c.ssid = "home";
    c.password = "correct horse";
    c.lat = 40.71;
    c.lon = -74.01;
    c.place = "New York";
    return c;
}

int main() {
    std::string err;

    // Round trip: what the device writes, it reads back.
    {
        Config c = base();
        c.metric = true;
        c.alertSound = true;
        c.clock24 = true;
        c.nightStartHour = 23;
        c.nightEndHour = 5;
        c.minBrightness = 10;
        c.maxBrightness = 80;
        c.iconSet = "flat";
        std::string text = serializeSettings(c);

        Config fresh = base();
        CHECK(applySettings(fresh, text.data(), text.size(), err));
        CHECK(fresh.metric && fresh.alertSound && fresh.clock24);
        CHECK(fresh.nightStartHour == 23 && fresh.nightEndHour == 5);
        CHECK(fresh.minBrightness == 10 && fresh.maxBrightness == 80);
        CHECK(fresh.iconSet == "flat");
    }

    // The overlay only ever carries the on-screen settings, never the WiFi password.
    {
        std::string text = serializeSettings(base());
        CHECK(text.find("password") == std::string::npos && text.find("ssid") == std::string::npos);
    }

    // Partial overlays change only what they name.
    {
        Config c = base();
        CHECK(apply(c, R"({"units":"metric"})", err));
        CHECK(c.metric);
        CHECK(c.nightStartHour == 22 && c.maxBrightness == 100 && !c.alertSound);
    }

    // Anything that isn't an on-screen setting is ignored, so a hand-edited or corrupted overlay
    // can't change the network or location.
    {
        Config c = base();
        CHECK(apply(c, R"({"wifi":{"ssid":"evil","password":"hunter22!"},"location":{"lat":1,"lon":2},"nws_contact":"x"})", err));
        CHECK(c.ssid == "home" && c.password == "correct horse" && c.lat == 40.71 && c.nwsContact.empty());
    }

    // Bad overlays are rejected whole and leave the config untouched.
    {
        Config c = base();
        CHECK(!apply(c, "not json", err) && err.find("JSON") != std::string::npos);
        CHECK(!c.metric);
        CHECK(!apply(c, R"({"units":"kelvin","alert_sound":true})", err));
        CHECK(!c.alertSound);  // the valid key beside the bad one is not applied either
        CHECK(!apply(c, R"({"brightness":{"min":90,"max":10}})", err) && err.find("brightness") != std::string::npos);
        CHECK(c.minBrightness == 15 && c.maxBrightness == 100);
        CHECK(!apply(c, R"({"icon_set":"../../etc"})", err) && err.find("icon_set") != std::string::npos);
        CHECK(c.iconSet == "classic");
        CHECK(!apply(c, R"({"night":{"start_hour":24}})", err));
        CHECK(c.nightStartHour == 22);
    }

    // Wrongly typed values are skipped rather than coerced.
    {
        Config c = base();
        CHECK(apply(c, R"({"alert_sound":"yes","night":{"start_hour":"late"}})", err));
        CHECK(!c.alertSound && c.nightStartHour == 22);
        CHECK(apply(c, R"({"clock_24h":"yes"})", err));
        CHECK(!c.clock24);  // a non-boolean is ignored, not coerced
    }

    return checkFailures();
}
