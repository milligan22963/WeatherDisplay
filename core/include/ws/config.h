#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace ws {

// A place besides home that a tap on the place name can switch to.
struct Location {
    std::string name;       // shown on screen; required
    double lat = 0;
    double lon = 0;
};

constexpr size_t kMaxMoreLocations = 6;

// Contents of weather.json at the root of the SD card. Written by tools/ws-config,
// read by the firmware. Both go through the same parse/validate code below so
// the tool can't produce a file the device would reject.
struct Config {
    std::string ssid;
    std::string password;       // empty = open network
    double lat = 0;
    double lon = 0;
    std::string place;          // display name only, optional
    std::vector<Location> moreLocations;  // "more_locations": places to look at by tapping the name; home stays first
    bool metric = false;        // false: F / mph, true: C / km/h
    int refreshMinutes = 15;    // Open-Meteo's "current" block only updates every 15 minutes
    int stormRefreshMinutes = 5; // used instead while thunder, freezing rain or heavy snow is forecast within a few hours
    int nightStartHour = 22;    // screen forced off from here...
    int nightEndHour = 6;       // ...until here (local time); equal = never
    int minBrightness = 15;     // percent, applied in the dark
    int maxBrightness = 100;    // percent, applied in bright light
    double indoorOffsetC = 0;   // trim for the indoor sensor (SHT31 on I2C): a case warms it, so this is usually negative
    int presenceMm = 1000;      // ToF distance under which someone is "present"
    bool nwsAlerts = false;     // US only: show National Weather Service warnings and watches
    std::string nwsContact;     // identifies this device to the NWS (e.g. a website or email); optional
    bool clock24 = false;       // false: 4:15 PM, true: 16:15 (clock, sun times, hourly labels, night hours)
    bool alertSound = false;    // beep for a new warning; needs a speaker on JP1
    std::string iconSet = "classic";  // folder under icons/ on the SD card; see validIconSetName()
    bool rotate180 = false;     // landscape is fixed; this flips it for a case with USB on the other side
};

constexpr const char* kConfigFileName = "weather.json";

// Icon sets are folders under icons/ on the SD card, so a name is a folder name: short, lowercase,
// and nothing that could be a path ("..", "/").
bool validIconSetName(const std::string& name);

// Returns false and sets err if the document is malformed or fails validate().
bool parseConfig(const char* json, size_t len, Config& out, std::string& err);

// Home is location 0, then moreLocations in order.
int locationCount(const Config& c);
std::string locationName(const Config& c, int index);  // home with no name reads "Weather"

// A copy of the config pointed at one location: lat, lon and place are that location's. Used to
// build the forecast request for the place being viewed. An index out of range gives home.
Config atLocation(const Config& c, int index);

bool validateConfig(const Config& c, std::string& err);

std::string serializeConfig(const Config& c);

}  // namespace ws
