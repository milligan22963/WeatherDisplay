#include <cmath>

#include "check.h"
#include "ws/indoor.h"

using namespace ws;

static void frame(uint8_t out[kSht3xFrame], uint16_t t, uint16_t h) {
    out[0] = t >> 8; out[1] = t & 0xFF; out[2] = sht3xCrc(out, 2);
    out[3] = h >> 8; out[4] = h & 0xFF; out[5] = sht3xCrc(out + 3, 2);
}

int main() {
    // The worked example in Sensirion's datasheet: CRC of 0xBE 0xEF is 0x92.
    const uint8_t beef[2] = {0xBE, 0xEF};
    CHECK(sht3xCrc(beef, 2) == 0x92);

    uint8_t f[kSht3xFrame];
    double t = 0, h = 0;
    frame(f, 0x6666, 0x8000);  // 25.0 C, ~50 %
    CHECK(decodeSht3x(f, t, h));
    CHECK(std::fabs(t - 25.0) < 0.01);
    CHECK(std::fabs(h - 50.0) < 0.01);

    frame(f, 0x0000, 0xFFFF);  // the ends of the range: -45 C, 100 %
    CHECK(decodeSht3x(f, t, h));
    CHECK(std::fabs(t + 45.0) < 1e-9);
    CHECK(std::fabs(h - 100.0) < 1e-9);

    // A corrupted byte must be refused, in either half, and leave the outputs alone.
    frame(f, 0x6666, 0x8000);
    double t0 = 1.5, h0 = 2.5;
    f[1] ^= 0x01;
    CHECK(!decodeSht3x(f, t0, h0));
    frame(f, 0x6666, 0x8000);
    f[4] ^= 0x10;
    CHECK(!decodeSht3x(f, t0, h0));
    frame(f, 0x6666, 0x8000);
    f[2] ^= 0xFF;  // a bad CRC byte alone
    CHECK(!decodeSht3x(f, t0, h0));
    CHECK(t0 == 1.5 && h0 == 2.5);

    CHECK(std::fabs(indoorDisplayTemp(25.0, 0, true) - 25.0) < 1e-9);
    CHECK(std::fabs(indoorDisplayTemp(25.0, 0, false) - 77.0) < 1e-9);
    CHECK(std::fabs(indoorDisplayTemp(25.0, -2.0, true) - 23.0) < 1e-9);   // offset is in C...
    CHECK(std::fabs(indoorDisplayTemp(25.0, -2.0, false) - 73.4) < 1e-9);  // ...and applied before converting
    return checkFailures();
}
