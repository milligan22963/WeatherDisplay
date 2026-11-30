// Firmware: config from SD, WiFi + NTP, forecast fetch, sensors, backlight, touch. The screens
// are the LVGL UI in ui/; this file is the hardware glue around it.

#include <Arduino.h>
#include <BH1750.h>
#include <FS.h>
#include <HTTPClient.h>
#include <SD.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <VL53L0X.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <lvgl.h>

#include <esp_heap_caps.h>
#include <esp_system.h>

#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "pins.h"
#include "beeper.h"
#include "ws/alerts.h"
#include "ws/battery.h"
#include "ws/config.h"
#include "ws/diagnostics.h"
#include "ws/indoor.h"
#include "ws/power.h"
#include "ws/settings.h"
#include "ws/ui.h"
#include "ws/weather.h"

// ISRG Root X1, the anchor for api.open-meteo.com (Let's Encrypt), embedded via platformio.ini.
extern const char kRootCa[] asm("_binary_firmware_certs_isrg_root_x1_pem_start");

namespace
{

    constexpr uint32_t kWifiTimeoutMs = 20000;
    constexpr uint32_t kRetryMs = 60000;
    constexpr uint32_t kFirstRetryMs = 10000; // until the first forecast arrives, try again sooner
    constexpr uint32_t kLuxPeriodMs = 500;
    // On this network about a quarter of new internet connections lose their first packet, and lwIP waits
    // about 3 s before resending it, so the stock 5 s connect timeout let one more loss fail the whole attempt.
    constexpr int32_t kConnectTimeoutMs = 12000;
    constexpr uint32_t kBatteryPeriodMs = 30000; // one voltage sample (an average of many ADC reads) this often
    constexpr int kBatteryLogEvery = 10;         // log it every Nth sample, so every 5 minutes
    constexpr uint32_t kIndoorPeriodMs = 10000; // room temperature changes slowly; also keeps the sensor's own heating negligible
    constexpr uint32_t kIndoorConvertMs = 20;   // single-shot, high repeatability takes up to 15 ms
    constexpr int kIndoorMaxFailures = 3;       // this many bad reads in a row blank the line
    constexpr time_t kClockValid = 1700000000; // anything earlier means NTP hasn't set the clock
    constexpr const char *kApiHost = "api.open-meteo.com";
    constexpr int kTlsAllocFailed = -0x7F00; // MBEDTLS_ERR_SSL_ALLOC_FAILED
    constexpr uint32_t kAlertStaleMs = 60UL * 60UL * 1000UL; // a warning we can no longer refresh is dropped after this

    // Safety net for an appliance that runs unattended for months: a restart clears heap
    // fragmentation and any wedged WiFi state, at the cost of a few seconds of blank screen.
    constexpr int kMaxMemoryFailures = 3;                  // TLS out-of-memory this many fetches in a row
    constexpr uint32_t kMaxStaleMs = 3UL * 3600UL * 1000UL; // or no successful fetch for this long
    constexpr const char *kTouchCalFile = "/touchcal.bin";
    constexpr int kDrawBufLines = 24; // partial render buffer: 480 x 24 x 2 bytes

    // Every serial line starts with the uptime in seconds, so a pasted log shows what is fresh.
    void logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
    void logf(const char *fmt, ...)
    {
        char buf[384];
        int n = snprintf(buf, sizeof(buf), "[%7.1f] ", millis() / 1000.0);
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
        va_end(ap);
        Serial.print(buf);
    }

    TFT_eSPI tft;
    BH1750 lightMeter;
    VL53L0X tof;
    bool haveLight = false;
    bool haveTof = false;

    ws::Config cfg;
    ws::Forecast forecast;
    ws::Ui ui;
    ws::PowerPolicy *power = nullptr;
    Beeper beeper;
    std::vector<ws::Alert> alertList;
    ws::AlertBanner banner;
    uint32_t nextAlertMs = 0;
    uint32_t lastAlertOkMs = 0;
    int alertMemoryFailures = 0;
    bool alertFailureWasMemory = false;
    bool haveForecast = false;
    int memoryFailures = 0;
    bool lastFailureWasMemory = false;
    uint32_t lastSuccessMs = 0;
    uint32_t nextFetchMs = 0;

    // Looking at another place: a tap on the place name cycles through home and the config's
    // more_locations, and the screen returns home after kAwayTimeoutMs without a touch. Home's
    // last forecast is kept so returning is instant and never shows another place's data.
    constexpr uint32_t kAwayTimeoutMs = 5UL * 60UL * 1000UL;
    int viewIndex = 0;                  // 0 = home
    bool awayLoaded = false;            // the forecast on screen belongs to viewIndex
    bool pendingLocation = false;       // set by the tap, acted on in loop()
    ws::Forecast homeForecast;
    bool haveHome = false;
    uint32_t homeNextFetchMs = 0;
    int homeUtcOffset = 0;              // night hours and presence follow home's clock, not the place on screen
    uint32_t lastTouchMs = 0;

    // Latest sensor readings; the sensors are polled without blocking so LVGL keeps its frame rate.
    int distanceMm = ws::kNoReading;
#ifdef WS_DEBUG_SENSORS
    uint32_t tofSamples = 0, tofTimeouts = 0, tofLastMs = 0; // distance sensor health, shown by the debug line
#endif
    float lux = -1;
    uint32_t lastLuxMs = 0;

    // Optional SHT31 room sensor. Single-shot: send the command, read the six bytes ~20 ms later,
    // so nothing waits. Address 0x44, or 0x45 with the ADDR pad bridged; 0 = not fitted.
    // Battery voltage from the board's BAT_ADC divider (IO34), sampled every kBatteryPeriodMs.
    ws::BatteryMonitor battery;
    uint32_t lastBatteryMs = 0;
    int batterySamples = 0;
    bool batteryWasLow = false;

    // Heap diagnosis: the largest free block at the start of the fetch, to spot it shrinking during one.
    size_t fetchStartLargest = 0;
    bool heapDumped = false;

    uint8_t indoorAddr = 0;
    bool indoorPending = false;
    uint32_t indoorSentMs = 0;
    uint32_t lastIndoorMs = 0;
    int indoorFailures = 0;
    bool indoorShown = false;

    esp_reset_reason_t bootReason = ESP_RST_UNKNOWN; // why this run started; read once in setup()
    uint8_t activeRotation = 1;
    bool pendingUnitsRefetch = false;   // set by the settings window, acted on in loop()
    bool recalibrateRequested = false;
    bool lastScreenOn = true;
    int lastBrightness = -1;
    int lastMinute = -1;

    lv_color_t *drawBuf = nullptr;
    lv_disp_draw_buf_t drawBufDesc;
    lv_disp_drv_t dispDrv;
    lv_indev_drv_t indevDrv;

    // ── Backlight ────────────────────────────────────────────────────────────────

    void setBacklight(int percent)
    {
        ledcWrite(kBacklightLedcChannel, (uint32_t)(percent * 255 / 100));
    }

    // ── LVGL glue ────────────────────────────────────────────────────────────────

    void flushCb(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px)
    {
        uint32_t w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
        tft.startWrite();
        tft.setAddrWindow(a->x1, a->y1, w, h);
        tft.pushColors(reinterpret_cast<uint16_t *>(&px->full), w * h, true); // true: swap bytes for the panel
        tft.endWrite();
        lv_disp_flush_ready(drv);
    }

    void touchCb(lv_indev_drv_t *, lv_indev_data_t *d)
    {
        uint16_t x, y;
        if (tft.getTouch(&x, &y))
        {
            d->state = LV_INDEV_STATE_PRESSED;
            d->point.x = x;
            d->point.y = y;
            lastTouchMs = millis();
            if (power)
                power->wake(millis());
        }
        else
        {
            d->state = LV_INDEV_STATE_RELEASED;
        }
    }

    // LVGL reads icons through a file-system driver; this one serves them from the SD card.
    // Paths arrive without the drive letter, e.g. "/icons/rain-96.png".
    void *fsOpen(lv_fs_drv_t *, const char *path, lv_fs_mode_t mode)
    {
        if (mode != LV_FS_MODE_RD)
            return nullptr;
        File f = SD.open(path);
        if (!f)
            return nullptr;
        return new File(f);
    }

    lv_fs_res_t fsClose(lv_fs_drv_t *, void *p)
    {
        File *f = static_cast<File *>(p);
        f->close();
        delete f;
        return LV_FS_RES_OK;
    }

    lv_fs_res_t fsRead(lv_fs_drv_t *, void *p, void *buf, uint32_t btr, uint32_t *br)
    {
        *br = static_cast<File *>(p)->read(static_cast<uint8_t *>(buf), btr);
        return LV_FS_RES_OK;
    }

    lv_fs_res_t fsSeek(lv_fs_drv_t *, void *p, uint32_t pos, lv_fs_whence_t whence)
    {
        SeekMode m = whence == LV_FS_SEEK_SET ? SeekSet : whence == LV_FS_SEEK_CUR ? SeekCur
                                                                                   : SeekEnd;
        return static_cast<File *>(p)->seek(pos, m) ? LV_FS_RES_OK : LV_FS_RES_UNKNOWN;
    }

    lv_fs_res_t fsTell(lv_fs_drv_t *, void *p, uint32_t *pos)
    {
        *pos = static_cast<File *>(p)->position();
        return LV_FS_RES_OK;
    }

    void initLvgl()
    {
        lv_init();

        size_t px = (size_t)ws::kScreenW * kDrawBufLines;
        drawBuf = static_cast<lv_color_t *>(malloc(px * sizeof(lv_color_t)));
        lv_disp_draw_buf_init(&drawBufDesc, drawBuf, nullptr, px);
        lv_disp_drv_init(&dispDrv);
        dispDrv.hor_res = ws::kScreenW;
        dispDrv.ver_res = ws::kScreenH;
        dispDrv.flush_cb = flushCb;
        dispDrv.draw_buf = &drawBufDesc;
        lv_disp_drv_register(&dispDrv);

        lv_indev_drv_init(&indevDrv);
        indevDrv.type = LV_INDEV_TYPE_POINTER;
        indevDrv.read_cb = touchCb;
        lv_indev_drv_register(&indevDrv);

        static lv_fs_drv_t fs;
        lv_fs_drv_init(&fs);
        fs.letter = 'S';
        fs.open_cb = fsOpen;
        fs.close_cb = fsClose;
        fs.read_cb = fsRead;
        fs.seek_cb = fsSeek;
        fs.tell_cb = fsTell;
        lv_fs_drv_register(&fs);
    }

    // ── Setup helpers ────────────────────────────────────────────────────────────

    // For failures before the UI exists: draws straight to the panel and stops.
    void showFatal(const char *line1, const char *line2)
    {
        logf("FATAL: %s %s\n", line1, line2);
        tft.fillScreen(TFT_BLACK);
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(TFT_RED, TFT_BLACK);
        tft.setTextFont(4);
        tft.drawString(line1, tft.width() / 2, tft.height() / 2 - 20);
        tft.setTextColor(TFT_WHITE, TFT_BLACK);
        tft.setTextFont(2);
        tft.drawString(line2, tft.width() / 2, tft.height() / 2 + 20);
        for (;;)
            delay(1000);
    }

    bool loadConfig(std::string &err)
    {
        File f = SD.open(String("/") + ws::kConfigFileName);
        if (!f)
        {
            err = "no weather.json on the SD card";
            return false;
        }
        std::string text;
        while (f.available())
            text += (char)f.read();
        f.close();
        return ws::parseConfig(text.data(), text.size(), cfg, err);
    }

    // ── On-screen settings ──────────────────────────────────────────────────────────────────
    // Kept in settings.json, an overlay on weather.json (see ws/settings.h); the device never
    // rewrites weather.json, which holds the WiFi password.

    void loadSettingsOverlay()
    {
        // Absent until the settings window has been used; checking first keeps the SD library from
        // logging a red "does not exist" error on every normal first boot.
        String path = String("/") + ws::kSettingsFileName;
        if (!SD.exists(path))
            return;
        File f = SD.open(path);
        if (!f)
            return;
        std::string text;
        while (f.available())
            text += (char)f.read();
        f.close();
        std::string err;
        if (ws::applySettings(cfg, text.data(), text.size(), err))
            logf("settings.json applied: units %s, icons %s, sound %s, night %d-%d, brightness %d-%d\n",
                          cfg.metric ? "metric" : "imperial", cfg.iconSet.c_str(), cfg.alertSound ? "on" : "off",
                          cfg.nightStartHour, cfg.nightEndHour, cfg.minBrightness, cfg.maxBrightness);
        else
            logf("ignoring settings.json: %s\n", err.c_str());
    }

    // Written to a temporary file and renamed into place, so a power cut mid-write can't leave a
    // truncated settings.json (which would just be ignored, but would lose the user's changes).
    void saveSettingsOverlay()
    {
        std::string text = ws::serializeSettings(cfg);
        String finalPath = String("/") + ws::kSettingsFileName;
        String tmpPath = "/settings.tmp";
        File w = SD.open(tmpPath, FILE_WRITE);
        if (!w)
        {
            logf("settings: cannot write to the SD card\n");
            return;
        }
        size_t n = w.write((const uint8_t *)text.data(), text.size());
        w.close();
        if (n != text.size())
        {
            logf("settings: short write, keeping the previous file\n");
            SD.remove(tmpPath);
            return;
        }
        SD.remove(finalPath); // FAT won't rename over an existing file
        if (SD.rename(tmpPath, finalPath))
            logf("settings saved\n");
        else
            logf("settings: rename failed\n");
    }

    // Icon sets are the folders under /icons on the card, so adding a set is just copying a folder
    // there. Names that couldn't be a valid icon_set are skipped.
    std::vector<std::string> scanIconSets()
    {
        std::vector<std::string> sets;
        File dir = SD.open("/icons");
        if (dir && dir.isDirectory())
        {
            for (File e = dir.openNextFile(); e; e = dir.openNextFile())
            {
                if (e.isDirectory() && ws::validIconSetName(e.name()))
                    sets.push_back(e.name());
            }
        }
        std::sort(sets.begin(), sets.end());
        return sets;
    }

    const char *resetReasonText(esp_reset_reason_t r)
    {
        switch (r)
        {
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_EXT: return "reset button";
        case ESP_RST_SW: return "software restart"; // including this firmware's own self-restart
        case ESP_RST_PANIC: return "crash";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        default: return "unknown";
        }
    }

    const char *cardTypeName(uint8_t t); // defined with the SD mounting code below

    // Minutes from now until a millis() deadline, rounded up, never negative.
    int minutesUntil(uint32_t deadlineMs, uint32_t now)
    {
        int32_t ms = (int32_t)(deadlineMs - now); // wrap-safe
        return ms <= 0 ? 0 : (int)((ms + 59999) / 60000);
    }

    // The About screen's diagnostics: the things that were awkward to find out without a laptop on
    // the serial port. A software restart as the last start means the self-restart safety net fired
    // (nothing else restarts the board); a brownout points at the USB supply.
    std::vector<std::string> aboutLines()
    {
        uint32_t now = millis();
        char buf[96];
        std::vector<std::string> lines;

        snprintf(buf, sizeof(buf), "WeatherScreen, built %s", __DATE__);
        lines.push_back(buf);
        snprintf(buf, sizeof(buf), "WiFi  %s   %d dBm", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
        lines.push_back(buf);
        snprintf(buf, sizeof(buf), "Memory  %uK free, largest block %uK", (unsigned)(ESP.getFreeHeap() / 1000),
                 (unsigned)(ESP.getMaxAllocHeap() / 1000));
        lines.push_back(buf);
        snprintf(buf, sizeof(buf), "SD card  %s, %llu MB", cardTypeName(SD.cardType()),
                 SD.cardSize() / (1024ULL * 1024ULL));
        lines.push_back(buf);
        lines.push_back(ws::formatUptime(esp_timer_get_time() / 1000000LL) + ", last start: " +
                        resetReasonText(bootReason));

        if (haveForecast)
        {
            snprintf(buf, sizeof(buf), "Forecast  updated %s, next in %d min",
                     ws::formatAgo((now - lastSuccessMs) / 1000).c_str(), minutesUntil(nextFetchMs, now));
            lines.push_back(buf);
        }
        else
        {
            lines.push_back("Forecast  not received yet");
        }
        lines.push_back("Battery  " + battery.describe());
        if (!cfg.nwsAlerts)
            lines.push_back("NWS alerts  off");
        else if (lastAlertOkMs != 0)
            lines.push_back("NWS alerts  checked " + ws::formatAgo((now - lastAlertOkMs) / 1000));
        else
            lines.push_back("NWS alerts  not checked yet");
        return lines;
    }

    // Runs inside an LVGL event, so it only records what to do; loop() does the slow parts.
    void onSettingsChanged(const ws::Config &c)
    {
        bool unitsChanged = c.metric != cfg.metric;
        bool soundTurnedOn = c.alertSound && !cfg.alertSound;
        cfg.metric = c.metric;
        cfg.iconSet = c.iconSet;
        cfg.alertSound = c.alertSound;
        cfg.clock24 = c.clock24;
        cfg.nightStartHour = c.nightStartHour;
        cfg.nightEndHour = c.nightEndHour;
        cfg.minBrightness = c.minBrightness;
        cfg.maxBrightness = c.maxBrightness;
        if (power)
            power->setConfig(cfg);
        saveSettingsOverlay();
        if (unitsChanged)
            pendingUnitsRefetch = true; // Open-Meteo returns the unit it is asked for
        if (soundTurnedOn)
            beeper.play(kReadyChirp); // lets a speaker be checked from the settings window
    }

    void onRecalibrateRequested() { recalibrateRequested = true; }

    const char *cardTypeName(uint8_t t)
    {
        switch (t)
        {
        case CARD_MMC: return "MMC";
        case CARD_SD: return "SD";
        case CARD_SDHC: return "SDHC";
        default: return "unknown";
        }
    }

    // Some cards won't initialise in SPI mode at the library's default 4 MHz, and a card that
    // fails is indistinguishable from "no card" unless we say why. Try again at slower clocks,
    // and log what answered, so a bad card can be told from a bad file.
    bool mountSd()
    {
        const uint32_t speedsHz[] = {4000000, 1000000, 400000};
        for (uint32_t hz : speedsHz)
        {
            for (int attempt = 0; attempt < 2; attempt++)
            {
                if (SD.begin(kPinSdCs, SPI, hz))
                {
                    uint8_t type = SD.cardType();
                    if (type == CARD_NONE)
                    {
                        SD.end();
                        continue;
                    }
                    logf("SD mounted at %u kHz: %s, %llu MB\n", (unsigned)(hz / 1000), cardTypeName(type),
                                  SD.cardSize() / (1024ULL * 1024ULL));
                    return true;
                }
                SD.end();
                delay(200); // let the card settle before asking again
            }
            logf("SD: no response at %u kHz\n", (unsigned)(hz / 1000));
        }
        return false;
    }

    // Shows a prompt for a moment and reports whether a finger stayed on the panel through it.
    // This is how to force a recalibration without pulling the SD card to delete touchcal.bin.
    // Raw pressure is used because the panel isn't calibrated yet, and a run of consecutive
    // samples is required so one noisy reading can't trigger it.
    bool touchHeldAtBoot()
    {
        constexpr uint16_t kPressedZ = 600; // TFT_eSPI's own default touch threshold
        constexpr int kWindowMs = 1500;
        constexpr int kStepMs = 20;
        constexpr int kHeldSamples = 15; // 300 ms continuous

        tft.fillScreen(TFT_BLACK);
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
        tft.setTextFont(2);
        tft.drawString("Hold the screen now to recalibrate touch", tft.width() / 2, tft.height() / 2);

        int run = 0;
        for (int t = 0; t < kWindowMs; t += kStepMs)
        {
            run = tft.getTouchRawZ() > kPressedZ ? run + 1 : 0;
            if (run >= kHeldSamples)
                return true;
            delay(kStepMs);
        }
        return false;
    }

    // The resistive panel needs calibrating once per rotation; the result is kept on the SD card.
    // force skips the saved calibration and runs it again.
    void calibrateTouch(uint8_t rotation, bool force)
    {
        uint16_t cal[5];
        File f = (force || !SD.exists(kTouchCalFile)) ? File() : SD.open(kTouchCalFile);  // absent on a fresh card
        if (f && f.size() == sizeof(cal) + 1 && f.read() == rotation && f.read((uint8_t *)cal, sizeof(cal)) == sizeof(cal))
        {
            f.close();
            tft.setTouch(cal);
            return;
        }
        if (f)
            f.close();

        tft.fillScreen(TFT_BLACK);
        tft.setTextDatum(MC_DATUM);
        tft.setTextFont(2);
        tft.drawString("Touch the arrows at each corner", tft.width() / 2, tft.height() / 2);
        tft.calibrateTouch(cal, TFT_MAGENTA, TFT_BLACK, 15);
        tft.setTouch(cal);

        File w = SD.open(kTouchCalFile, FILE_WRITE);
        if (w)
        {
            w.write(rotation);
            w.write((uint8_t *)cal, sizeof(cal));
            w.close();
        }
    }

    // Why the station last dropped or failed to join, from the ESP32's own disconnect event.
    uint8_t lastDisconnectReason = 0;

    void onWifiEvent(WiFiEvent_t event, WiFiEventInfo_t info)
    {
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
        {
            lastDisconnectReason = info.wifi_sta_disconnected.reason;
            logf("WiFi disconnect event, reason %u\n", lastDisconnectReason);
        }
    }

    const char *authName(wifi_auth_mode_t m)
    {
        switch (m)
        {
        case WIFI_AUTH_OPEN: return "open";
        case WIFI_AUTH_WEP: return "WEP";
        case WIFI_AUTH_WPA_PSK: return "WPA";
        case WIFI_AUTH_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
        default: return "other";
        }
    }

    // Called after a failed join. Logs everything useful and returns a short on-screen reason.
    // The scan separates "can't see the network" (wrong band, out of range, hidden) from
    // "can see it but won't join" (wrong password, or a security mode this chip lacks).
    std::string diagnoseWifi()
    {
        logf("WiFi join failed: ssid \"%s\" (%u bytes), password %u bytes, status %d, last reason %u\n",
                      cfg.ssid.c_str(), (unsigned)cfg.ssid.size(), (unsigned)cfg.password.size(),
                      (int)WiFi.status(), lastDisconnectReason);
        auto edgeSpace = [](const std::string &s)
        { return !s.empty() && (isspace((unsigned char)s.front()) || isspace((unsigned char)s.back())); };
        if (edgeSpace(cfg.ssid) || edgeSpace(cfg.password))
            logf("WARNING: ssid or password has leading/trailing whitespace\n");

        int n = WiFi.scanNetworks();
        bool found = false;
        wifi_auth_mode_t auth = WIFI_AUTH_OPEN;
        logf("scan: %d networks\n", n);
        for (int i = 0; i < n; i++)
        {
            bool match = WiFi.SSID(i) == cfg.ssid.c_str();
            logf("  %s \"%s\"  ch %d  %d dBm  %s\n", match ? "*" : " ", WiFi.SSID(i).c_str(),
                          (int)WiFi.channel(i), (int)WiFi.RSSI(i), authName(WiFi.encryptionType(i)));
            if (match && !found)
            {
                found = true;
                auth = WiFi.encryptionType(i);
            }
        }
        WiFi.scanDelete();

        if (!found)
            return "SSID not visible (2.4GHz?)";
        if (auth == WIFI_AUTH_WPA3_PSK)
            return "network is WPA3-only";
        if (lastDisconnectReason == 2 || lastDisconnectReason == 15 || lastDisconnectReason == 202 ||
            lastDisconnectReason == 204)
            return "wrong password?";
        return "join failed, reason " + std::to_string(lastDisconnectReason);
    }

    bool connectWifi()
    {
        if (WiFi.status() == WL_CONNECTED)
            return true;
        static bool hooked = false;
        if (!hooked)
        {
            WiFi.onEvent(onWifiEvent);
            hooked = true;
        }
        lastDisconnectReason = 0;
        // Start clean: don't let credentials cached in flash by an earlier sketch interfere, and
        // don't write ours back there.
        WiFi.persistent(false);
        WiFi.disconnect(true);
        delay(100);
        WiFi.mode(WIFI_STA);
        // The ESP32 sleeps its radio between access-point beacons by default, which showed up as 126 ms
        // average (313 ms worst) pings on a quiet LAN and, on a busy network, TCP connects that never
        // completed within 5 s. This is mains-powered, so keep the radio awake.
        WiFi.setSleep(false);
        WiFi.begin(cfg.ssid.c_str(), cfg.password.empty() ? nullptr : cfg.password.c_str());
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < kWifiTimeoutMs)
            delay(250);
        if (WiFi.status() == WL_CONNECTED)
        {
            logf("WiFi connected: %s, %d dBm, ch %d\n", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(),
                          (int)WiFi.channel());
            return true;
        }
        return false;
    }

    // ── Fetching ────────────────────────────────────────────────────────────────
    // Blocks for as long as WiFi, NTP and the HTTPS request take (seconds), during which the UI
    // doesn't redraw or read touch. Moving it to its own task is the fix if that gets annoying.

    // Certificate validation needs real time, so wait for NTP (which also gives us the clock).
    bool ensureClock(std::string &err)
    {
        if (time(nullptr) >= kClockValid)
            return true;
        ui.setStatus("Waiting for time server...");
        lv_timer_handler(); // paint it before the wait blocks
        configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
        for (int i = 0; i < 40 && time(nullptr) < kClockValid; i++)
            delay(250);
        if (time(nullptr) < kClockValid)
        {
            err = "Time server not answering";
            logf("NTP: no reply in 10 s, will retry\n");
            return false;
        }
        return true;
    }

    // GET with a longer connect timeout, and one immediate retry if the connection itself failed. A real
    // answer (any HTTP status) is returned as is, and so is an out-of-memory failure, which a retry cannot fix.
    // On a failure the HTTPClient is left as the caller expects, so client.lastError() still describes it.
    int getWithRetry(HTTPClient &http, WiFiClientSecure &client, const String &url, const char *what,
                     const char *accept = nullptr)
    {
        http.setConnectTimeout(kConnectTimeoutMs);
        uint32_t start = millis();
        int code = http.GET();
        if (code > 0)
            return code;
        char tlsError[100] = "";
        int tlsCode = client.lastError(tlsError, sizeof(tlsError));
        if (tlsCode == kTlsAllocFailed)
            return code;
        logf("%s: connect failed after %u ms (http %d, tls %d \"%s\"), retrying once\n", what,
             (unsigned)(millis() - start), code, tlsCode, tlsError);
        http.end();
        if (!http.begin(client, url))
            return code;
        if (accept)
            http.addHeader("Accept", accept); // end() and begin() both clear the headers set by addHeader()
        code = http.GET();
        logf("%s: retry %s\n", what, code > 0 ? "worked" : "failed too");
        return code;
    }

    bool fetchForecast(std::string &err)
    {
        lastFailureWasMemory = false;
        if (!connectWifi())
        {
            err = diagnoseWifi();
            return false;
        }
        if (!ensureClock(err))
            return false;

        // "connection refused" from HTTPClient covers DNS, TCP and TLS-handshake failures alike,
        // and a handshake that can't get a big enough block of heap fails the same way. Log the
        // inputs to tell them apart: free heap, the largest single block, and signal.
        uint32_t fetchStart = millis();
        logf("fetch: %s, heap free %u, largest block %u, rssi %d dBm\n", ws::locationName(cfg, viewIndex).c_str(),
             (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (int)WiFi.RSSI());
        fetchStartLargest = ESP.getMaxAllocHeap();

        // The network part runs in its own scope so the TLS client, with its two 16 KB buffers, is gone before the
        // forecast is parsed. Parsing allocates the forecast's long-lived arrays on a boot's first fetch; made while
        // the buffers were still held they landed just above them, and when the buffers were freed the 32 KB hole
        // under them could no longer rejoin the big free block (largest block 110,580 -> 77,812; found with the
        // heap probe, 2026-11-30).
        String body;
        int code;
        {
            WiFiClientSecure client;
            client.setCACert(kRootCa);
            HTTPClient http;
            http.setTimeout(15000);
            String url = String("https://") + kApiHost + ws::buildForecastQuery(ws::atLocation(cfg, viewIndex)).c_str();
            if (!http.begin(client, url))
            {
                err = "http begin failed";
                return false;
            }
            code = getWithRetry(http, client, url, "fetch");
            body = code > 0 ? http.getString() : String();
            http.end();
            if (code <= 0)
            {
                char tlsError[100] = "";
                int tlsCode = client.lastError(tlsError, sizeof(tlsError));
                logf("fetch failed after %u ms: http %d, tls error %d \"%s\", heap free %u, largest block %u, rssi %d dBm\n",
                     (unsigned)(millis() - fetchStart), code, tlsCode, tlsError, (unsigned)ESP.getFreeHeap(),
                     (unsigned)ESP.getMaxAllocHeap(), (int)WiFi.RSSI());
                lastFailureWasMemory = tlsCode == kTlsAllocFailed;
                err = tlsCode == kTlsAllocFailed ? std::string("TLS: out of memory")
                                                 : std::string("HTTP error ") + HTTPClient::errorToString(code).c_str();
                return false;
            }
        }
        logf("fetch ok in %u ms\n", (unsigned)(millis() - fetchStart));
        if (!ws::parseForecast(body.c_str(), body.length(), forecast, err))
        {
            if (code != 200)
                err = "HTTP " + std::to_string(code) + ": " + err;
            return false;
        }
        return true;
    }

    // What the status line shows when nothing is wrong with the data: a low battery, else a missing sensor.
    std::string normalStatus();

    std::string sensorWarning()
    {
        if (!haveLight && !haveTof)
            return "no sensors";
        if (!haveLight)
            return "no light sensor";
        if (!haveTof)
            return "no distance sensor";
        return "";
    }

    std::string normalStatus()
    {
        if (battery.low())
            return "Low battery";
        return sensorWarning();
    }

    void goHome(uint32_t now)
    {
        if (viewIndex == 0)
            return;
        viewIndex = 0;
        if (!haveHome)
        {
            nextFetchMs = now;
            return;
        }
        forecast = homeForecast;
        nextFetchMs = homeNextFetchMs; // usually overdue by now, so the loop refreshes it at once
        awayLoaded = true;
        ui.setPlace(ws::locationName(cfg, 0), ws::locationCount(cfg) > 1);
        ui.setAlert(banner);
        ui.showForecast(forecast, time(nullptr));
        ui.setStatus(normalStatus());
    }

    // Warnings are home's: they are fetched for home only. While looking elsewhere they are hidden
    // (they would sit under the wrong name), except a warning, which brings the screen home.
    void showBanner()
    {
        if (viewIndex == 0)
        {
            ui.setAlert(banner);
            return;
        }
        if (banner.active && banner.warning)
            goHome(millis());
        else
            ui.setAlert(ws::AlertBanner());
    }

    // Heap checkpoints: where the largest free block shrinks shows what is carving it up.
    void logHeap(const char *where)
    {
        logf("heap@%s: free %u, largest block %u\n", where, (unsigned)ESP.getFreeHeap(),
                      (unsigned)ESP.getMaxAllocHeap());
    }

    // Find where the free pieces of the heap are, without walking it: take the largest free block, then the next
    // largest, and so on, note where each one is, copy the bytes of whatever sits between the biggest piece and the
    // piece below it (the thing that splits the region), and give everything back at once. The copy is made while the
    // pieces are still held: freeing them merges them with free neighbours and overwrites the block headers there.
    // heap_caps_dump() would list every block, but it keeps the heap locked while it prints, and the interrupt
    // watchdog resets the board long before the 1,100 lines are out (it did, in a reboot loop, 2026-11-30).
    void probeHeap(const char *why)
    {
        constexpr int kSpans = 5;
        constexpr size_t kLead = 8, kMaxCopy = 1536; // bytes before the gap (the first block header) and the most copied
        struct Span
        {
            uintptr_t addr;
            size_t size;
        };
        Span spans[kSpans];
        void *held[kSpans];
        uint8_t copy[kLead + kMaxCopy];
        size_t copied = 0;
        uintptr_t copyFrom = 0;
        size_t gapSize = 0;
        int n = 0;
        for (; n < kSpans; n++)
        {
            size_t sz = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
            if (sz < 2048)
                break;
            held[n] = heap_caps_malloc(sz, MALLOC_CAP_8BIT);
            if (!held[n])
                break;
            spans[n] = {(uintptr_t)held[n], sz};
        }
        for (int i = 1; i < n; i++) // order by address
            for (int j = i; j > 0 && spans[j].addr < spans[j - 1].addr; j--)
                std::swap(spans[j], spans[j - 1]);
        int big = 0; // the biggest piece, and the gap just below it
        for (int i = 1; i < n; i++)
            if (spans[i].size > spans[big].size)
                big = i;
        if (big > 0)
        {
            uintptr_t from = spans[big - 1].addr + spans[big - 1].size;
            if (spans[big].addr > from)
            {
                gapSize = spans[big].addr - from;
                copyFrom = from - kLead;
                copied = kLead + std::min(gapSize, kMaxCopy);
                memcpy(copy, (const void *)copyFrom, copied);
            }
        }
        for (int i = 0; i < n; i++) // nothing is printed while the heap is held
            heap_caps_free(held[i]);

        logf("heapprobe (%s): %d free pieces over 2 KB, free %u, largest block %u, was %u at the start of the fetch\n",
             why, n, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)fetchStartLargest);
        for (int i = 0; i < n; i++)
            logf("  free piece %d: 0x%08x to 0x%08x, %u bytes\n", i, (unsigned)spans[i].addr,
                 (unsigned)(spans[i].addr + spans[i].size), (unsigned)spans[i].size);
        if (copied)
        {
            logf("  gap below the biggest piece: %u bytes in use (copied while held), %u bytes shown from 0x%08x\n",
                 (unsigned)gapSize, (unsigned)copied, (unsigned)copyFrom);
            for (size_t off = 0; off < copied; off += 32)
            {
                char hex[100], txt[40];
                size_t m = std::min<size_t>(32, copied - off);
                for (size_t k = 0; k < m; k++)
                {
                    snprintf(hex + k * 3, 4, "%02x ", copy[off + k]);
                    txt[k] = (copy[off + k] >= 32 && copy[off + k] < 127) ? (char)copy[off + k] : '.';
                }
                txt[m] = 0;
                logf("    %08x: %s|%s|\n", (unsigned)(copyFrom + off), hex, txt);
            }
        }
        logf("heapprobe end\n");
    }

    // Takes one battery reading when it is due. BAT_ADC is the midpoint of a 100 k / 100 k divider on the cell,
    // so the cell voltage is twice what the pin sees; 16 reads smooth the ESP32 ADC's noise.
    void pollBattery(uint32_t now)
    {
        if (batterySamples != 0 && now - lastBatteryMs < kBatteryPeriodMs)
            return;
        lastBatteryMs = now;
        uint32_t sum = 0;
        for (int i = 0; i < 16; i++)
            sum += analogReadMilliVolts(kPinBatteryAdc);
        battery.add((int)(sum / 16) * 2);
        if (batterySamples++ % kBatteryLogEvery == 0)
            logf("battery: %s\n", battery.describe().c_str());
        if (battery.low() != batteryWasLow)
        {
            batteryWasLow = battery.low();
            logf("battery: %s\n", batteryWasLow ? "LOW, the board will shut down soon" : "no longer low");
            if (haveForecast)
                ui.setStatus(normalStatus());
        }
    }

    void refreshForecast(uint32_t now)
    {
        std::string err;
        // A TLS handshake needs a large block of heap, and LVGL's decoded-icon cache (about 28 KB
        // for the daily screen's 96 px icon) was starving it: the first fetch worked, every later
        // one failed with "SSL - Memory allocation failed". Drop the cache first. The visible
        // screen keeps showing (nothing redraws during the fetch) and the icons decode again after.
        lv_img_cache_invalidate_src(nullptr);
        if (fetchForecast(err))
        {
            haveForecast = true;
            memoryFailures = 0;
            lastSuccessMs = now;
            int waitMin = ws::refreshMinutesFor(cfg, forecast);
            nextFetchMs = now + (uint32_t)waitMin * 60000UL;
            awayLoaded = true;
            if (viewIndex == 0)
            {
                homeForecast = forecast;
                haveHome = true;
                homeNextFetchMs = nextFetchMs;
                homeUtcOffset = forecast.utcOffsetSeconds;
            }
            ui.setPlace(ws::locationName(cfg, viewIndex), ws::locationCount(cfg) > 1);
            logf("next refresh in %d min%s\n", waitMin, ws::hazardousWeatherSoon(forecast) ? " (storm cadence)" : "");
            ui.setStatus(normalStatus());
            logHeap("before-show");
            if (!heapDumped && fetchStartLargest > ESP.getMaxAllocHeap() + 10000)
            {
                heapDumped = true; // once per boot is plenty
                probeHeap("largest block shrank during the fetch");
            }
            ui.showForecast(forecast, time(nullptr));
            logf("forecast updated\n");
            logHeap("after-show");
        }
        else
        {
            nextFetchMs = now + (haveForecast ? kRetryMs : kFirstRetryMs);
            // A place we have never loaded must not show under its own name with another place's
            // forecast: go back to home's.
            if (viewIndex != 0 && !awayLoaded && haveHome)
            {
                logf("could not load that place, back to home\n");
                goHome(now);
                nextFetchMs = now + kRetryMs;
            }
            ui.setStatus(err);
            logf("fetch failed: %s\n", err.c_str());

            memoryFailures = lastFailureWasMemory ? memoryFailures + 1 : 0;
            if (memoryFailures >= kMaxMemoryFailures || now - lastSuccessMs >= kMaxStaleMs)
            {
                logf("restarting: %d memory failures in a row, %u s since the last good fetch\n",
                              memoryFailures, (unsigned)((now - lastSuccessMs) / 1000));
                delay(200); // let the log flush
                ESP.restart();
            }
        }
    }

    // A tap on the place name: the next place, or home after the last. Runs from loop(), not the tap.
    void cycleLocation(uint32_t now)
    {
        int count = ws::locationCount(cfg);
        if (count < 2)
            return;
        int next = (viewIndex + 1) % count;
        if (next == 0)
        {
            goHome(now);
            return;
        }
        viewIndex = next;
        awayLoaded = false;
        ui.setStatus("Updating " + ws::locationName(cfg, next) + "...");
        lv_timer_handler(); // paint the message before the fetch blocks
        refreshForecast(now);
    }

    // One request to the National Weather Service, streamed straight into the parser through a
    // filter: a single real alert is 7-12 KB, which we neither can nor need to buffer.
    bool fetchAlerts(std::vector<ws::Alert> &out, std::string &err)
    {
        alertFailureWasMemory = false;
        if (!connectWifi())
        {
            err = "WiFi down";
            return false;
        }
        if (!ensureClock(err))
            return false;

        logf("alerts: heap free %u, largest block %u\n", (unsigned)ESP.getFreeHeap(),
                      (unsigned)ESP.getMaxAllocHeap());
        WiFiClientSecure client;
        client.setCACert(kRootCa); // api.weather.gov chains to the same ISRG Root X1 as Open-Meteo
        HTTPClient http;
        http.setTimeout(15000);
        http.useHTTP10(true); // no chunked encoding, so the body can be streamed as-is
        http.setUserAgent(ws::alertsUserAgent(cfg).c_str());
        http.addHeader("Accept", "application/geo+json");
        String url = String("https://") + ws::kAlertsHost + ws::buildAlertsQuery(cfg).c_str();
        if (!http.begin(client, url))
        {
            err = "http begin failed";
            return false;
        }
        int code = getWithRetry(http, client, url, "alerts", "application/geo+json");
        if (code <= 0)
        {
            char tlsError[100] = "";
            int tlsCode = client.lastError(tlsError, sizeof(tlsError));
            logf("alerts failed: http %d, tls error %d \"%s\", heap free %u, largest block %u\n", code,
                          tlsCode, tlsError, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
            alertFailureWasMemory = tlsCode == kTlsAllocFailed;
            err = alertFailureWasMemory ? std::string("TLS: out of memory")
                                        : std::string("HTTP error ") + HTTPClient::errorToString(code).c_str();
            http.end();
            return false;
        }
        bool parsed = ws::parseAlertsFrom(http.getStream(), out, err);
        http.end();
        if (code != 200)
        {
            // A 4xx here is usually a point outside the US, and the body says so.
            err = "NWS HTTP " + std::to_string(code) + (parsed ? "" : ": " + err);
            return false;
        }
        return parsed;
    }

    void refreshAlerts(uint32_t now)
    {
        lv_img_cache_invalidate_src(nullptr); // same heap reasoning as refreshForecast
        std::vector<ws::Alert> list;
        std::string err;
        if (fetchAlerts(list, err))
        {
            alertMemoryFailures = 0;
            lastAlertOkMs = now;
            ws::AlertBanner b = ws::pickBanner(list);
            bool storm = haveForecast && ws::hazardousWeatherSoon(forecast);
            int waitMin = ws::alertRefreshMinutes(storm, b.active);
            nextAlertMs = now + (uint32_t)waitMin * 60000UL;
            logf("alerts: %u active, banner \"%s\", next poll in %d min\n", (unsigned)list.size(),
                          b.active ? b.text.c_str() : "none", waitMin);
            // Quiet at night (the screen still lights up): the household's phones wake it anyway.
            time_t nowUtc = time(nullptr);
            int hourNow = haveForecast && nowUtc > kClockValid ? ws::localHour(nowUtc, homeUtcOffset) : -1;
            if (ws::shouldBeep(b, banner, cfg.alertSound, hourNow, cfg.nightStartHour, cfg.nightEndHour))
                beeper.play(kWarningTone);
            banner = b;
            showBanner();
        }
        else
        {
            nextAlertMs = now + kRetryMs;
            logf("alerts fetch failed: %s\n", err.c_str());
            alertMemoryFailures = alertFailureWasMemory ? alertMemoryFailures + 1 : 0;
            if (alertMemoryFailures >= kMaxMemoryFailures)
            {
                logf("restarting: repeated TLS out-of-memory on the alerts fetch\n");
                delay(200);
                ESP.restart();
            }
            // A warning stays up until a poll succeeds, but a banner we can't refresh for an
            // hour can't be trusted any more.
            if (banner.active && now - lastAlertOkMs >= kAlertStaleMs)
            {
                banner = ws::AlertBanner();
                showBanner();
            }
        }
    }

    // A single bad read is noise; several in a row mean the sensor is gone, so blank the line
    // rather than leave a stale temperature on show.
    void indoorFailed()
    {
        logf("indoor: read failed\n");
        if (++indoorFailures >= kIndoorMaxFailures && indoorShown)
        {
            indoorShown = false;
            ui.setIndoor(false, 0, 0);
        }
    }

    void pollIndoor(uint32_t now)
    {
        if (!indoorAddr)
            return;
        if (!indoorPending)
        {
            if (now - lastIndoorMs < kIndoorPeriodMs)
                return;
            lastIndoorMs = now;
            Wire.beginTransmission(indoorAddr);
            Wire.write(0x24); // single shot, high repeatability, no clock stretching
            Wire.write(0x00);
            if (Wire.endTransmission() == 0)
            {
                indoorPending = true;
                indoorSentMs = now;
            }
            else
                indoorFailed();
            return;
        }
        if (now - indoorSentMs < kIndoorConvertMs)
            return;
        indoorPending = false;
        uint8_t buf[ws::kSht3xFrame];
        double tempC, humidity;
        if (Wire.requestFrom((int)indoorAddr, (int)ws::kSht3xFrame) == (int)ws::kSht3xFrame)
        {
            for (size_t i = 0; i < ws::kSht3xFrame; i++)
                buf[i] = Wire.read();
            if (ws::decodeSht3x(buf, tempC, humidity))
            {
                indoorFailures = 0;
                indoorShown = true;
                ui.setIndoor(true, tempC, humidity);
                return;
            }
        }
        indoorFailed();
    }

    // Non-blocking sensor polling: take a reading only when one is ready.
    void pollSensors(uint32_t now)
    {
        pollIndoor(now);
        if (haveTof && (tof.readReg(VL53L0X::RESULT_INTERRUPT_STATUS) & 0x07) != 0)
        {
            uint16_t mm = tof.readRangeContinuousMillimeters();
            distanceMm = tof.timeoutOccurred() ? ws::kNoReading : mm;
#ifdef WS_DEBUG_SENSORS
            tofSamples++;
            tofLastMs = now;
            if (tof.timeoutOccurred())
                tofTimeouts++;
#endif
        }
        if (haveLight && now - lastLuxMs >= kLuxPeriodMs)
        {
            lastLuxMs = now;
            lux = lightMeter.readLightLevel();
        }
    }

} // namespace

void setup()
{
    // Silence the amplifier before anything else. The ESP32's default pull-down on IO4 can hold AUDIO_EN low
    // (amplifier on) with a floating input until Beeper::begin() runs a few seconds later, which is audible.
    pinMode(kPinAudioEnable, OUTPUT);
    digitalWrite(kPinAudioEnable, HIGH); // amplifier off
    pinMode(kPinAudioIn, OUTPUT);
    digitalWrite(kPinAudioIn, LOW);

    Serial.begin(115200);
    delay(200);
    bootReason = esp_reset_reason();
    logf("reset reason: %s\n", resetReasonText(bootReason));

    tft.init();
    analogSetPinAttenuation(kPinBatteryAdc, ADC_11db); // full 0-3.1 V range: the pin sees at most about 2.1 V
    ledcSetup(kBacklightLedcChannel, 5000, 8);
    ledcAttachPin(kPinBacklight, kBacklightLedcChannel);
    setBacklight(60);

    // Landscape. The case may put USB on either side, hence rotate180 in the config, which
    // is read after the SD card is up; until then use the default.
    tft.setRotation(1);
    tft.fillScreen(TFT_BLACK);

    logHeap("boot");
    if (!mountSd())
        showFatal("Cannot read the SD card", "FAT32, 32 GB or less, with weather.json. Re-seat it or try another card.");

    std::string err;
    if (!loadConfig(err))
        showFatal("Bad weather.json", err.c_str());
    loadSettingsOverlay();
    logHeap("config");
    uint8_t rotation = cfg.rotate180 ? 3 : 1;
    activeRotation = rotation;
    tft.setRotation(rotation);
    bool recalibrate = touchHeldAtBoot();
    if (recalibrate)
    {
        // Let go first, or the calibration's first target registers instantly.
        while (tft.getTouchRawZ() > 100)
            delay(20);
        delay(300);
    }
    calibrateTouch(rotation, recalibrate);
    power = new ws::PowerPolicy(cfg);

    Wire.begin(kPinI2cSda, kPinI2cScl);
    std::string found;
    for (uint8_t a = 1; a < 127; a++)
    {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0)
        {
            char hex[8];
            snprintf(hex, sizeof(hex), " 0x%02X", a);
            found += hex;
        }
    }
    logf("I2C devices:%s\n", found.c_str());
    haveLight = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE);
    tof.setTimeout(200);
    haveTof = tof.init();
    if (haveTof)
        tof.startContinuous(100);
    for (uint8_t a : {0x44, 0x45})
    {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0)
        {
            indoorAddr = a;
            break;
        }
    }
    char shtAt[16] = "";
    if (indoorAddr)
        snprintf(shtAt, sizeof(shtAt), " at 0x%02X", indoorAddr);
    logf("BH1750 %s, VL53L0X %s, SHT31 %s%s\n", haveLight ? "ok" : "missing", haveTof ? "ok" : "missing",
         indoorAddr ? "ok" : "not fitted", shtAt);

    logHeap("sensors");
    // No chirp at boot: it was annoying on every power-up. The speaker is still checked by the chirp that plays
    // when alert sound is switched on in the settings window.
    beeper.begin(kPinAudioIn, kPinAudioEnable, kToneLedcChannel);

    initLvgl();
    logHeap("lvgl");
    ws::Ui::SettingsHooks hooks;
    hooks.changed = onSettingsChanged;
    hooks.recalibrate = onRecalibrateRequested;
    hooks.about = aboutLines;
    hooks.iconSets = scanIconSets;
    ui.setSettingsHooks(hooks);
    ui.begin(cfg, "S:");
    ui.setPlace(ws::locationName(cfg, 0), ws::locationCount(cfg) > 1);
    ui.setPlaceHook([] { pendingLocation = true; });
    ui.setStatus("connecting...");
    lv_timer_handler(); // paint once before the first (slow) fetch
    logHeap("ui");
}

void loop()
{
    uint32_t now = millis();

    if (recalibrateRequested)
    {
        recalibrateRequested = false;
        calibrateTouch(activeRotation, true); // blocks, drawing straight to the panel
        ui.redraw();
    }
    if (pendingUnitsRefetch)
    {
        pendingUnitsRefetch = false;
        if (viewIndex != 0)
        {
            viewIndex = 0; // a settings change is about home; the forecast kept for it is in the old units
            haveHome = false;
        }
        ui.setSettingsFooter("Updating forecast...");
        lv_timer_handler(); // paint the message before the fetch blocks
        refreshForecast(now);
        ui.setSettingsFooter(""); // back to blank
    }

    if (pendingLocation)
    {
        pendingLocation = false;
        cycleLocation(now);
    }
    if (viewIndex != 0 && now - lastTouchMs >= kAwayTimeoutMs)
        goHome(now);
    if (now >= nextFetchMs)
        refreshForecast(now);
    // Alerts wait for the first forecast, which brings up WiFi and the clock the TLS check needs.
    if (cfg.nwsAlerts && time(nullptr) > kClockValid && now >= nextAlertMs)
        refreshAlerts(now);
    beeper.update(now);

    pollSensors(now);
    pollBattery(now);

    // A key typed in the serial monitor: 'h' probes the heap, to compare a healthy boot with a bad one.
    while (Serial.available())
        if (Serial.read() == 'h')
            probeHeap("requested over serial");

    ws::PowerInputs in;
    time_t utc = time(nullptr);
    bool clockValid = utc > kClockValid;
    if (haveForecast && clockValid)
        in.localHour = ws::localHour(utc, homeUtcOffset);
    in.distanceMm = distanceMm;
    in.lux = lux;
    in.alertActive = banner.active && banner.warning;
    ws::Decision d = power->update(in, now);
#ifdef WS_DEBUG_SENSORS
    // Live readings once a second, for breadboarding the sensors (make flash-debug).
    static uint32_t lastDebugMs = 0;
    if (now - lastDebugMs >= 1000)
    {
        static uint32_t lastSamples = 0;
        uint32_t perSecond = tofSamples - lastSamples; // a healthy continuous-mode sensor gives about 10
        lastSamples = tofSamples;
        lastDebugMs = now;
        logf("sensors: distance %d mm (%u new/s, %u timeouts total, last new %u ms ago), lux %.1f -> screen %s, %d%%\n",
             distanceMm, (unsigned)perSecond, (unsigned)tofTimeouts, (unsigned)(now - tofLastMs), lux,
             d.screenOn ? "on" : "off", d.brightness);
    }
#endif
    if (d.screenOn != lastScreenOn || d.brightness != lastBrightness)
    {
        setBacklight(d.screenOn ? d.brightness : 0);
        lastScreenOn = d.screenOn;
        lastBrightness = d.brightness;
    }

    // The clock in the corner changes once a minute.
    if (haveForecast && clockValid)
    {
        int minute = (int)((utc / 60) % 60);
        if (minute != lastMinute)
        {
            lastMinute = minute;
            ui.setClock(utc);
        }
    }

    lv_timer_handler();
    delay(5);
}
