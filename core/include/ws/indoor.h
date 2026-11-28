#pragma once
#include <cstddef>
#include <cstdint>

namespace ws {

// Sensirion SHT3x (SHT31-D) single-shot reading: temperature then humidity, each a big-endian
// 16-bit word followed by its CRC-8 (polynomial 0x31, start 0xFF). Six bytes in all.
constexpr size_t kSht3xFrame = 6;

uint8_t sht3xCrc(const uint8_t* data, size_t n);

// False when either CRC fails (a noisy bus), leaving the outputs untouched.
bool decodeSht3x(const uint8_t frame[kSht3xFrame], double& tempC, double& humidityPct);

// The indoor figure as shown on screen: the reading plus the configured offset, in the display units.
double indoorDisplayTemp(double tempC, double offsetC, bool metric);

}  // namespace ws
