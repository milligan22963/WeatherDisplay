#pragma once

#include <Arduino.h>

// Short alert tones through the board's SC8002B amplifier, played without blocking the main
// loop (call update() every pass).
//
// The amplifier is shut down by default: R11 pulls SHUTDOWN high, so AUDIO_EN (IO4) must be
// driven LOW to turn it on, and it sleeps again when a pattern ends. The tone is a PWM square
// wave on IO26; the board's RC filter at the amplifier input rounds it off. A low duty cycle
// keeps small speakers from being driven hard. Speaker goes across JP1 (SP+ / SP-), a bridge
// output, so neither lead is grounded.
class Beeper {
public:
    struct Step {
        uint16_t freqHz; // 0 = silence
        uint16_t ms;
    };

    void begin(int pwmPin, int enablePin, int ledcChannel)
    {
        pwmPin_ = pwmPin;
        enablePin_ = enablePin;
        channel_ = ledcChannel;
        pinMode(enablePin_, OUTPUT);
        digitalWrite(enablePin_, HIGH); // amplifier off
        ledcAttachPin(pwmPin_, channel_);
        ledcWrite(channel_, 0);
    }

    template <size_t N>
    void play(const Step (&steps)[N])
    {
        steps_ = steps;
        count_ = N;
        index_ = 0;
        active_ = true;
        digitalWrite(enablePin_, LOW); // amplifier on
        apply(millis());
    }

    void update(uint32_t now)
    {
        if (!active_ || now - stepStart_ < steps_[index_].ms)
            return;
        if (++index_ >= count_)
        {
            stop();
            return;
        }
        apply(now);
    }

    bool busy() const { return active_; }

private:
    static constexpr uint8_t kDuty = 64; // of 255: 25%, roughly half the power of a 50% square wave

    void apply(uint32_t now)
    {
        stepStart_ = now;
        const Step &s = steps_[index_];
        if (s.freqHz == 0)
        {
            ledcWrite(channel_, 0);
            return;
        }
        ledcSetup(channel_, s.freqHz, 8); // retunes the timer; the pin stays attached
        ledcWrite(channel_, kDuty);
    }

    void stop()
    {
        ledcWrite(channel_, 0);
        digitalWrite(enablePin_, HIGH); // amplifier off
        active_ = false;
    }

    const Step *steps_ = nullptr;
    size_t count_ = 0;
    size_t index_ = 0;
    uint32_t stepStart_ = 0;
    bool active_ = false;
    int pwmPin_ = -1, enablePin_ = -1, channel_ = 0;
};

// Two alternating tones, three bursts: hard to mistake for anything else the kitchen beeps at.
inline constexpr Beeper::Step kWarningTone[] = {
    {880, 200}, {0, 60}, {1175, 200}, {0, 60}, {880, 200}, {0, 60}, {1175, 200}, {0, 450},
    {880, 200}, {0, 60}, {1175, 200}, {0, 60}, {880, 200}, {0, 60}, {1175, 200}, {0, 450},
    {880, 200}, {0, 60}, {1175, 200}, {0, 60}, {880, 200}, {0, 60}, {1175, 200},
};

// A short rising chirp when alert sound is switched on in the settings window, so a speaker can be
// checked without waiting for a warning. (It no longer plays at boot.)
inline constexpr Beeper::Step kReadyChirp[] = {{1568, 110}, {0, 40}, {2093, 150}};
