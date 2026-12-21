// Host preview for the LVGL UI: renders each view of the real fixture forecast to a PPM and
// drives a simulated touch pointer through the UI's own tap/swipe handling.
//
//   ws-ui-preview <forecast.json> <assets dir> <out dir>
//
// Exit status is the number of failed navigation checks. Needs network at configure time
// (CMake fetches LVGL), so it sits behind -DWS_UI_PREVIEW=ON and `make preview`.

#include <lvgl.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <vector>

#include "ws/ui.h"

namespace {

std::vector<uint16_t> framebuffer(ws::kScreenW * ws::kScreenH);
lv_color_t drawBuf[ws::kScreenW * ws::kScreenH];

struct Pointer {
    int x = 0, y = 0;
    bool down = false;
} pointer;

int failures = 0;

#define EXPECT(cond)                                                    \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                 \
        }                                                               \
    } while (0)

void flush(lv_disp_drv_t* drv, const lv_area_t* a, lv_color_t* px) {
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) framebuffer[y * ws::kScreenW + x] = px++->full;
    lv_disp_flush_ready(drv);
}

void readPointer(lv_indev_drv_t*, lv_indev_data_t* d) {
    d->point.x = pointer.x;
    d->point.y = pointer.y;
    d->state = pointer.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void pump(int ms) {
    for (int t = 0; t < ms; t += 5) {
        lv_tick_inc(5);
        lv_timer_handler();
    }
}

void touch(int x, int y, bool down) {
    pointer.x = x;
    pointer.y = y;
    pointer.down = down;
    pump(60);  // the indev polls every 30 ms
}

void tap(int x, int y) {
    touch(x, y, true);
    touch(x, y, false);
    pump(400);  // let the slide animation finish
}

void swipe(int x0, int x1, int y) {
    touch(x0, y, true);
    for (int i = 1; i <= 4; i++) touch(x0 + (x1 - x0) * i / 4, y, true);
    touch(x1, y, false);
    pump(400);
}

void writePpm(const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << ws::kScreenW << " " << ws::kScreenH << "\n255\n";
    for (uint16_t v : framebuffer) {
        unsigned char rgb[3] = {(unsigned char)(((v >> 11) & 31) * 255 / 31), (unsigned char)(((v >> 5) & 63) * 255 / 63),
                                (unsigned char)((v & 31) * 255 / 31)};
        f.write(reinterpret_cast<char*>(rgb), 3);
    }
}

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: %s <forecast.json> <assets dir> <out dir>\n", argv[0]);
        return 2;
    }
    std::string body = slurp(argv[1]);
    std::string assets = argv[2], out = argv[3];

    lv_init();
    static lv_disp_draw_buf_t db;
    lv_disp_draw_buf_init(&db, drawBuf, nullptr, ws::kScreenW * ws::kScreenH);
    static lv_disp_drv_t dd;
    lv_disp_drv_init(&dd);
    dd.hor_res = ws::kScreenW;
    dd.ver_res = ws::kScreenH;
    dd.flush_cb = flush;
    dd.draw_buf = &db;
    lv_disp_drv_register(&dd);

    static lv_indev_drv_t id;
    lv_indev_drv_init(&id);
    id.type = LV_INDEV_TYPE_POINTER;
    id.read_cb = readPointer;
    lv_indev_drv_register(&id);

    ws::Forecast f;
    std::string err;
    if (!ws::parseForecast(body.data(), body.size(), f, err)) {
        std::fprintf(stderr, "forecast: %s\n", err.c_str());
        return 2;
    }
    ws::Config cfg;
    cfg.place = "Home";

    ws::Ui ui;
    auto heap = [](const char* when) {
        lv_mem_monitor_t m;
        lv_mem_monitor(&m);
        std::printf("LVGL heap %s: %u of %u bytes used, largest free block %u\n", when,
                    (unsigned)(m.total_size - m.free_size), (unsigned)m.total_size, (unsigned)m.free_biggest_size);
    };
    heap("at init");
    ui.begin(cfg, "S:" + assets);
    int placeTaps = 0;
    ui.setPlace("Home", true);  // more than one place: shows the down arrow
    ui.setPlaceHook([&] { placeTaps++; });
    heap("after begin()");
    ui.showForecast(f, f.time);
    pump(100);
    heap("after first render");
    ui.setIndoor(true, 22.0, 41.2);  // a room sensor is fitted: the daily screen gets its line
    pump(100);

    const char* names[] = {"daily", "hourly", "weekly", "sun"};
    for (int i = 0; i < ws::kViewCount; i++) {
        ui.setView(static_cast<ws::View>(i), false);
        pump(100);
        writePpm(out + "/" + names[i] + ".ppm");
    }

    // Storm banner: amber when thunder is coming, red when it's here.
    ws::Forecast soon = f;
    soon.hourly[2].code = 95;
    ui.setView(ws::View::Daily, false);
    ui.showForecast(soon, soon.time);
    pump(100);
    writePpm(out + "/storm-soon.ppm");
    ws::Forecast here = f;
    here.current.code = 95;
    ui.showForecast(here, here.time);
    pump(100);
    writePpm(out + "/storm-now.ppm");
    here.current.code = 96;
    ui.showForecast(here, here.time);
    pump(100);
    writePpm(out + "/hail.ppm");
    here.current.code = 67;
    ui.showForecast(here, here.time);
    pump(100);
    writePpm(out + "/freezing-rain.ppm");
    ui.showForecast(f, f.time);  // back to the plain forecast for the navigation checks
    pump(100);

    // NWS alert bar: a warning (red) and a watch (amber) on top of the normal forecast.
    ws::AlertBanner warn;
    warn.active = warn.warning = true;
    warn.text = "SEVERE THUNDERSTORM WARNING +1";
    ui.setAlert(warn);
    pump(100);
    writePpm(out + "/alert-warning.ppm");
    ui.setView(ws::View::Hourly, false);
    pump(100);
    writePpm(out + "/alert-hourly.ppm");
    ui.setView(ws::View::Daily, false);
    ws::AlertBanner watch;
    watch.active = true;
    watch.text = "TORNADO WATCH";
    ui.setAlert(watch);
    pump(100);
    writePpm(out + "/alert-watch.ppm");
    watch.text = "FLOOD WATCH";
    ui.setAlert(watch);
    pump(100);
    writePpm(out + "/alert-flood.ppm");
    ui.setAlert(ws::AlertBanner());  // cleared again for the navigation checks
    pump(100);

    // Tapping the alert bar opens the list of every active alert; Done, 30 s, or all-clear closes it.
    {
        using namespace ws::layout;
        auto entry = [](const char* t, bool w) {
            ws::AlertEntry e;
            e.text = t;
            e.warning = w;
            return e;
        };
        ws::AlertBanner many;
        many.active = many.warning = true;
        many.text = "TORNADO WARNING +3";
        many.items = {entry("Tornado Warning", true), entry("Severe Thunderstorm Warning", true),
                      entry("Severe Thunderstorm Watch", false), entry("Flood Watch", false)};
        ui.setAlert(many);
        pump(100);
        const int barX = kAlertBarX + kAlertBarW / 2, barY = kAlertBarY + kAlertBarH / 2;
        tap(barX, barY);
        EXPECT(ui.inAlertList());
        EXPECT(ui.view() == ws::View::Daily);  // the tap did not also turn the page
        writePpm(out + "/alert-list.ppm");

        ui.showForecast(f, f.time);  // a refresh must not pull the list away
        pump(100);
        EXPECT(ui.inAlertList());

        many.items.push_back(entry("Winter Storm Watch", false));  // the set changes while it is open
        many.text = "TORNADO WARNING +4";
        ui.setAlert(many);
        pump(100);
        EXPECT(ui.inAlertList());

        tap(kDoneX + kDoneW / 2, kDoneY + kDoneH / 2);
        EXPECT(!ui.inAlertList());

        tap(barX, barY);
        EXPECT(ui.inAlertList());
        pump(29000);
        EXPECT(ui.inAlertList());
        pump(3000);
        EXPECT(!ui.inAlertList());  // 30 s untouched

        tap(barX, barY);
        EXPECT(ui.inAlertList());
        ui.setAlert(ws::AlertBanner());  // all clear while reading it
        pump(400);
        EXPECT(!ui.inAlertList());

        many.items.assign(6, entry("Severe Thunderstorm Watch", false));  // a full list, with some left out
        many.hidden = 4;
        many.text = "SEVERE THUNDERSTORM WATCH +9";
        many.warning = false;
        ui.setAlert(many);
        pump(100);
        tap(barX, barY);
        writePpm(out + "/alert-list-full.ppm");
        tap(kDoneX + kDoneW / 2, kDoneY + kDoneH / 2);
        EXPECT(!ui.inAlertList());

        // The settings window and the list never open over each other.
        ui.openSettings();
        pump(400);
        ui.openAlertList();
        EXPECT(!ui.inAlertList());
        ui.closeSettings();
        pump(400);
        ui.setAlert(ws::AlertBanner());
        pump(100);
        ui.openAlertList();  // nothing to list
        EXPECT(!ui.inAlertList());
    }

    // Navigation through the real input path. Views wrap, and a swipe left means "next".
    ui.setView(ws::View::Daily, false);
    pump(100);
    tap(400, 160);
    EXPECT(ui.view() == ws::View::Hourly);
    swipe(300, 180, 160);
    EXPECT(ui.view() == ws::View::Weekly);
    swipe(300, 180, 160);
    EXPECT(ui.view() == ws::View::Sun);
    swipe(300, 180, 160);
    EXPECT(ui.view() == ws::View::Daily);  // wrapped
    swipe(180, 300, 160);
    EXPECT(ui.view() == ws::View::Sun);  // swipe right = back (wraps the other way)
    swipe(180, 300, 160);
    EXPECT(ui.view() == ws::View::Weekly);
    tap(40, 160);
    EXPECT(ui.view() == ws::View::Hourly);  // left edge = back
    touch(300, 160, true);
    touch(320, 165, true);  // 20 px of jitter is still a tap, not a swipe
    touch(320, 165, false);
    pump(400);
    EXPECT(ui.view() == ws::View::Weekly);

    // The longest status messages the firmware shows must fit beside the page dots.
    ui.setView(ws::View::Daily, false);
    ui.setStatus("Waiting for time server...");
    pump(100);
    writePpm(out + "/status-long.ppm");
    ui.setStatus("");
    pump(100);

    // The place name is a button when there are several places, and only then.
    ui.setView(ws::View::Daily, false);
    pump(100);
    int taps0 = placeTaps;
    tap(40, 20);
    EXPECT(placeTaps == taps0 + 1);
    EXPECT(ui.view() == ws::View::Daily);  // it did not also count as a left-edge "back" tap
    tap(40, 80);                           // same column, below the name: ordinary navigation
    EXPECT(placeTaps == taps0 + 1 && ui.view() == ws::View::Sun);
    ui.setView(ws::View::Daily, false);
    pump(100);
    swipe(300, 180, 160);  // a swipe that starts on the name is still a swipe
    EXPECT(ui.view() == ws::View::Hourly);
    ui.setView(ws::View::Daily, false);
    pump(100);
    tap(300, 20);  // beyond the name: the clock area, an ordinary tap
    EXPECT(placeTaps == taps0 + 1 && ui.view() == ws::View::Hourly);
    ui.setView(ws::View::Daily, false);
    ui.setPlace("Home", false);
    ui.showForecast(f, f.time);
    pump(100);
    writePpm(out + "/daily-single.ppm");
    tap(40, 20);
    EXPECT(placeTaps == taps0 + 1 && ui.view() == ws::View::Sun);  // a single place: just navigation
    ui.setPlace("Home", true);
    ui.setView(ws::View::Daily, false);
    ui.showForecast(f, f.time);
    pump(100);
    // With the thunder pill up, the name's button gives way to it.
    ws::Forecast stormy = f;
    stormy.hourly[2].code = 95;
    ui.setPlace("A very long place name", true);
    ui.showForecast(stormy, stormy.time);
    pump(100);
    writePpm(out + "/storm-longname.ppm");
    int pillBefore = placeTaps;
    tap(200, 20);  // on the pill
    EXPECT(placeTaps == pillBefore);
    ui.setPlace("Home", true);
    ui.setView(ws::View::Daily, false);
    ui.showForecast(f, f.time);
    pump(100);

    // ── Settings window, driven through the same pointer input ──────────────────────────────
    using namespace ws::layout;
    struct Seen {
        int changed = 0, recalibrate = 0;
        ws::Config last;
    } seen;
    ws::Ui::SettingsHooks hooks;
    hooks.changed = [&](const ws::Config& c) {
        seen.changed++;
        seen.last = c;
    };
    hooks.recalibrate = [&] { seen.recalibrate++; };
    // "ghost" is a set the card lists but which has no icon files, to check the fallback.
    hooks.iconSets = [] { return std::vector<std::string>{"classic", "flat", "outline", "ghost"}; };
    hooks.about = [] {
        return std::vector<std::string>{"WeatherScreen, built Nov  5 2026",
                                        "WiFi  192.168.1.217   -61 dBm",
                                        "Memory  164K free, largest block 110K",
                                        "SD card  SDHC, 1920 MB",
                                        "up 1d 03h, last start: power-on",
                                        "Forecast  updated 6 min ago, next in 9 min",
                                        "Battery  3.91 V, about 45%, discharging",
                                        "NWS alerts  checked 2 min ago"};
    };
    ui.setSettingsHooks(hooks);

    ui.setView(ws::View::Daily, false);
    pump(100);
    tap(kGearX + kGearSize / 2, kGearY + kGearSize / 2);
    EXPECT(ui.inSettings());
    EXPECT(ui.view() == ws::View::Daily);  // opening settings didn't also navigate
    int rowMid = kRowH / 2;
    tap(kUnitsX + kUnitsW * 3 / 4, kRowY[0] + rowMid);  // Metric
    EXPECT(seen.changed == 1 && seen.last.metric);
    tap(kUnitsX + kUnitsW / 4, kRowY[0] + rowMid);  // Imperial
    EXPECT(seen.changed == 2 && !seen.last.metric);

    // Icon style steps through the sets found on the card, and wraps. Each set is rendered on the
    // real daily screen; a listed set with no files falls back to classic rather than "No data".
    auto iconStep = [&](bool forward) {
        tap(forward ? kIconPlusX + 16 : kIconMinusX + 16, kRowY[1] + rowMid);
    };
    auto closeAndReopen = [&](const char* shot) {
        tap(kDoneX + kDoneW / 2, kDoneY + kDoneH / 2);
        EXPECT(!ui.inSettings());
        if (shot) writePpm(out + "/" + shot + ".ppm");
        tap(kGearX + kGearSize / 2, kGearY + kGearSize / 2);
        EXPECT(ui.inSettings());
    };
    int beforeIcons = seen.changed;
    iconStep(true);
    EXPECT(seen.changed == beforeIcons + 1 && seen.last.iconSet == "flat");
    EXPECT(ui.iconPath("rain", 48).find("/icons/flat/rain-48.png") != std::string::npos);
    closeAndReopen("daily-flat");
    iconStep(true);
    EXPECT(seen.last.iconSet == "outline");
    closeAndReopen("daily-outline");
    iconStep(true);
    EXPECT(seen.last.iconSet == "ghost");
    EXPECT(ui.iconPath("rain", 48).find("/icons/classic/rain-48.png") != std::string::npos);  // fell back
    iconStep(true);
    EXPECT(seen.last.iconSet == "classic");  // wrapped round
    iconStep(false);
    EXPECT(seen.last.iconSet == "ghost");    // and back the other way
    iconStep(false);
    iconStep(false);
    iconStep(false);
    EXPECT(seen.last.iconSet == "classic");
    EXPECT(ui.iconPath("rain", 48).find("/icons/classic/rain-48.png") != std::string::npos);
    writePpm(out + "/settings.ppm");

    tap(kSoundSwitchX + kSwitchW / 2, kRowY[2] + 16);
    EXPECT(seen.last.alertSound && !seen.last.clock24);  // the two switches on the row are independent
    tap(kSoundSwitchX + kSwitchW / 2, kRowY[2] + 16);
    EXPECT(!seen.last.alertSound);
    tap(kSwitchX + kSwitchW / 2, kRowY[2] + 16);
    EXPECT(seen.last.clock24 && !seen.last.alertSound);
    writePpm(out + "/settings-24h.ppm");
    closeAndReopen("daily-24h");  // clock, sunset line and night-hour labels follow the switch
    tap(kSwitchX + kSwitchW / 2, kRowY[2] + 16);
    EXPECT(!seen.last.clock24);

    // Night hours step by one and wrap round the clock (defaults 22 -> 6).
    tap(kStepStartPlusX + kStepBtnW / 2, kRowY[3] + rowMid);
    EXPECT(seen.last.nightStartHour == 23);
    tap(kStepStartPlusX + kStepBtnW / 2, kRowY[3] + rowMid);
    EXPECT(seen.last.nightStartHour == 0);  // wrapped
    tap(kStepStartMinusX + kStepBtnW / 2, kRowY[3] + rowMid);
    EXPECT(seen.last.nightStartHour == 23);
    tap(kStepEndPlusX + kStepBtnW / 2, kRowY[3] + rowMid);
    EXPECT(seen.last.nightEndHour == 7);
    tap(kStepEndMinusX + kStepBtnW / 2, kRowY[3] + rowMid);
    tap(kStepEndMinusX + kStepBtnW / 2, kRowY[3] + rowMid);
    EXPECT(seen.last.nightEndHour == 5);

    // Max-brightness slider: dragging reports nothing; lifting the finger reports once.
    int before = seen.changed;
    int maxY = kRowY[4] + rowMid;
    touch(kSliderX + kSliderW - 12, maxY, true);
    for (int i = 1; i <= 6; i++) touch(kSliderX + kSliderW - 12 - i * 14, maxY, true);
    EXPECT(seen.changed == before);
    touch(kSliderX + kSliderW - 12 - 6 * 14, maxY, false);
    pump(100);
    EXPECT(seen.changed == before + 1);
    EXPECT(seen.last.maxBrightness < 80 && seen.last.maxBrightness > 30);
    writePpm(out + "/settings-dragged.ppm");

    // The limits can't cross: pushing min above max drags max up with it.
    int minY = kRowY[5] + rowMid;
    touch(kSliderX + 20, minY, true);
    for (int i = 1; i <= 8; i++) touch(kSliderX + 20 + i * 20, minY, true);
    touch(kSliderX + 20 + 8 * 20, minY, false);
    pump(100);
    EXPECT(seen.last.minBrightness <= seen.last.maxBrightness);
    EXPECT(seen.last.minBrightness > 60);

    tap(kRecalX + kRecalW / 2, kRowY[6] + rowMid);
    EXPECT(seen.recalibrate == 1);
    EXPECT(ui.inSettings());  // the firmware decides what happens next

    // About screen: reached from settings, back returns to settings; it is part of the same window,
    // so idle and warnings close everything, and new data waits.
    tap(kAboutX + kAboutW / 2, kRowY[6] + rowMid);
    EXPECT(ui.inSettings() && ui.inAbout());
    writePpm(out + "/about.ppm");
    ui.showForecast(f, f.time);
    pump(100);
    EXPECT(ui.inAbout());  // fresh data doesn't pull the user off the screen
    tap(kDoneX + kDoneW / 2, kDoneY + kDoneH / 2);  // "Back" sits where "Done" does
    EXPECT(ui.inSettings() && !ui.inAbout());
    tap(kAboutX + kAboutW / 2, kRowY[6] + rowMid);
    EXPECT(ui.inAbout());
    pump(31000);  // untouched for 30 s: out of About and settings both
    EXPECT(!ui.inSettings() && !ui.inAbout());
    ui.openSettings();
    pump(400);
    tap(kAboutX + kAboutW / 2, kRowY[6] + rowMid);
    EXPECT(ui.inAbout());
    ws::AlertBanner storm;
    storm.active = storm.warning = true;
    storm.text = "TORNADO WARNING";
    ui.setAlert(storm);  // a warning takes the screen from About too
    pump(400);
    EXPECT(!ui.inSettings() && !ui.inAbout());
    ui.setAlert(ws::AlertBanner());
    pump(100);
    ui.openSettings();
    pump(400);

    tap(kDoneX + kDoneW / 2, kDoneY + kDoneH / 2);
    EXPECT(!ui.inSettings());

    // The window closes itself when left alone, and showForecast doesn't pull it away.
    ui.openSettings();
    pump(400);
    EXPECT(ui.inSettings());
    ui.showForecast(f, f.time);
    pump(100);
    EXPECT(ui.inSettings());
    pump(29000);
    EXPECT(ui.inSettings());
    pump(3000);
    EXPECT(!ui.inSettings());  // 30 s idle

    // A new warning takes the screen from the settings window, but the gear stays: settings can be
    // opened again with the warning up (a Flood Watch lasts a day).
    ui.openSettings();
    pump(400);
    ws::AlertBanner siren;
    siren.active = siren.warning = true;
    siren.text = "TORNADO WARNING";
    ui.setAlert(siren);
    pump(400);
    EXPECT(!ui.inSettings());
    tap(kGearX + kGearSize / 2, kGearY + kGearSize / 2);
    EXPECT(ui.inSettings());
    tap(kDoneX + kDoneW / 2, kDoneY + kDoneH / 2);
    EXPECT(!ui.inSettings());
    ui.setAlert(ws::AlertBanner());
    pump(100);

    std::printf(failures ? "ui checks: %d failure(s)\n" : "ui checks: ok\n", failures);
    return failures;
}
