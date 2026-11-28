#include "ws/indoor.h"

namespace ws {

uint8_t sht3xCrc(const uint8_t* data, size_t n) {
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < n; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
    return crc;
}

bool decodeSht3x(const uint8_t f[kSht3xFrame], double& tempC, double& humidityPct) {
    if (sht3xCrc(f, 2) != f[2] || sht3xCrc(f + 3, 2) != f[5]) return false;
    uint16_t rawT = (uint16_t)((f[0] << 8) | f[1]);
    uint16_t rawH = (uint16_t)((f[3] << 8) | f[4]);
    tempC = -45.0 + 175.0 * rawT / 65535.0;
    humidityPct = 100.0 * rawH / 65535.0;
    return true;
}

double indoorDisplayTemp(double tempC, double offsetC, bool metric) {
    double c = tempC + offsetC;
    return metric ? c : c * 9.0 / 5.0 + 32.0;
}

}  // namespace ws
