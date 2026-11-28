#pragma once

#include <cstddef>
#include <string>

#include "ws/config.h"

namespace ws {

// The few settings the device lets you change on its own screen: units, icon style, alert sound,
// 12/24-hour clock, night hours and brightness limits. They are saved as an overlay in settings.json on the SD card and applied
// on top of weather.json at boot. The device never rewrites weather.json, which holds the WiFi
// password: a power cut mid-write there could leave a config the board rejects at boot, while a
// damaged overlay is simply ignored.
constexpr const char* kSettingsFileName = "settings.json";

// The overlay for c: just the user-adjustable fields.
std::string serializeSettings(const Config& c);

// Applies the overlay's keys on top of c; keys that are absent keep c's value, and keys that are
// not on-screen settings (wifi, location, ...) are ignored. On any error c is left unchanged.
bool applySettings(Config& c, const char* json, size_t len, std::string& err);

}  // namespace ws
