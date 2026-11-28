#pragma once

#include <cstdint>
#include <string>

namespace ws {

// How long the device has been running, for the settings window: "up 12m", "up 3h 12m", "up 1d 03h".
// Two units at most, so it stays short enough to sit beside a button.
std::string formatUptime(int64_t seconds);

// How long ago something happened: "just now", "5 min ago", "3 h ago", "2 d ago". For the About screen's
// "forecast updated ..." line, where a stale display should be obvious.
std::string formatAgo(int64_t seconds);

}  // namespace ws
