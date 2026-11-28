#pragma once

// Pins that are not TFT_eSPI's (those are in platformio.ini). All read from the board's
// schematic (4.0inch_ESP32-32E_E32R40T_E32N40T_Schematic.pdf).
//
// I2C is on header P4, not the ESP32's default 21/22: pin 1 3V3, pin 2 SDA, pin 3 SCL,
// pin 4 GND, with 10k pull-ups to 3V3 already fitted (R33/R34).
constexpr int kPinI2cSda = 32;
constexpr int kPinI2cScl = 25;
constexpr int kPinSdCs = 5;     // SD uses the default VSPI pins: SCK 18, MISO 19, MOSI 23
constexpr int kPinBacklight = 27;

// Header JP3 exposes IO35 (pin 1) and IO39 (pin 2): input-only, ADC1, so usable with WiFi on.
constexpr int kPinJp3A = 35;
constexpr int kPinJp3B = 39;

// Audio: SC8002B amplifier. IO26 is the tone input, IO4 is AUDIO_EN (active LOW; the shutdown
// pin is pulled high). IO4 also drives the green channel of the RGB LED, which lights while a
// tone plays. LEDC channels 0/1 share a timer, and channel 0 is the backlight, so use 2.
constexpr int kPinAudioIn = 26;
constexpr int kPinAudioEnable = 4;
constexpr int kToneLedcChannel = 2;

constexpr int kBacklightLedcChannel = 0;
