#pragma once

#include <lvgl.h>

#include <cstdint>
#include <functional>
#include <vector>
#include <string>

#include "ws/alerts.h"
#include "ws/config.h"
#include "ws/views.h"
#include "ws/weather.h"

namespace ws {

constexpr int kScreenW = 480;
constexpr int kScreenH = 320;

// Positions the host preview's input test needs too, so they live here.
namespace layout {
// Bottom row of the forecast screens: status text, page dots, then the gear. The thunder pill
// is at the top, between the place name and the clock.
constexpr int kStormPillX = 135, kStormPillW = 190;
// The place name (top left) is a button when there is more than one place: a tap in this area, not
// a swipe, asks the firmware for the next place. Its width shrinks to leave the thunder pill alone.
constexpr int kPlaceTapH = 44;
constexpr int kDotsCenterX = kScreenW / 2;
constexpr int kGearSize = 40;
constexpr int kGearX = kScreenW - 8 - kGearSize;
constexpr int kGearY = kScreenH - 42;
// The NWS bar runs from the left margin to just short of the gear, so settings stay reachable while an alert is up
// (a Flood Watch can last a day).
constexpr int kAlertBarX = 8, kAlertBarW = kGearX - 6 - kAlertBarX;
constexpr int kAlertBarY = kScreenH - 36, kAlertBarH = 30;  // a tap on it opens the list of active alerts

// The alert list: a title row with Done (same place as in settings), then one row per alert.
constexpr int kAlertRowY = 52, kAlertRowH = 36, kAlertRowStep = 40;

// Settings screen: seven rows, 32 px high (resistive touch wants big targets).
constexpr int kRowH = 32;
constexpr int kRowY[7] = {44, 80, 116, 152, 188, 224, 260};  // units, icons, sound, night, max, min, recalibrate
constexpr int kUnitsX = 250, kUnitsW = 214;
constexpr int kIconMinusX = kUnitsX, kIconPlusX = kUnitsX + kUnitsW - 32;  // icon-style stepper, 32 px buttons
constexpr int kSwitchX = 400, kSwitchW = 64;                // the right-hand switch on the sound row (24-hour clock)
constexpr int kSoundSwitchX = 150;                          // the alert-sound switch, left of it on the same row
constexpr int kClockLabelX = 236, kClockLabelW = 156;       // "24 hour" caption, right-aligned against its switch
constexpr int kStepBtnW = 32;
constexpr int kStepStartMinusX = 186, kStepStartPlusX = 270, kStepEndMinusX = 334, kStepEndPlusX = 418;
constexpr int kSliderX = 230, kSliderW = 156;
constexpr int kDoneX = kScreenW - 106, kDoneY = 6, kDoneW = 90, kDoneH = 36;
constexpr int kRecalX = 16, kRecalW = 200;
constexpr int kAboutW = 96, kAboutX = kScreenW - 16 - kAboutW;  // beside the recalibrate button, same row
constexpr int kAboutLines = 8;                                  // diagnostics lines the About screen shows
}  // namespace layout

// The daily / hourly / weekly screens. Knows nothing about the display driver or sensors:
// the firmware (or the host preview) initialises LVGL, then calls begin() and feeds it data.
// A swipe or tap anywhere on a screen changes the view.
//
// Only the visible screen exists. The ESP32 has no PSRAM, and all three screens' widgets
// plus a decoded icon don't fit LVGL's heap together, so navigating builds the target from
// the stored forecast and LVGL deletes the old screen once the slide finishes.
class Ui {
public:
    // assetRoot is an LVGL path prefix such as "S:" (SD card root); icons are read from
    // <assetRoot>/icons/<name>-<size>.png.
    void begin(const Config& cfg, const std::string& assetRoot);

    void showForecast(const Forecast& f, int64_t nowUtc);
    void setClock(int64_t nowUtc);
    void setStatus(const std::string& text);
    // The room sensor's latest reading (raw, before the config's indoor_temp_offset_c). A line
    // "Indoor 72F  41%" shows under the sunrise/sunset line on the daily screen; valid=false
    // (no sensor, or it stopped answering) blanks it.
    void setIndoor(bool valid, double tempC, double humidityPct);
    // National Weather Service banner; rebuilds the screen when it changes.
    void setAlert(const AlertBanner& banner);

    // The on-screen settings window (gear, bottom right). The firmware supplies the hooks: it
    // owns saving, refetching after a units change, and the touch calibration routine.
    struct SettingsHooks {
        std::function<void(const Config&)> changed;  // a setting changed; sliders report on release
        std::function<void()> recalibrate;           // "Recalibrate touch" was pressed
        std::function<std::vector<std::string>()> about;  // diagnostics lines for the About screen, asked for when it opens
        std::function<std::vector<std::string>()> iconSets;  // icon folders found on the card, asked for when it opens
    };
    void setSettingsHooks(SettingsHooks hooks) { hooks_ = std::move(hooks); }

    // The name at the top left. With tappable set it shows a small down arrow and a tap on it calls
    // the hook (the firmware switches place); otherwise it is only a label. Takes effect when the
    // screen next rebuilds, which showForecast() does.
    void setPlace(const std::string& name, bool tappable);
    void setPlaceHook(std::function<void()> hook) { placeHook_ = std::move(hook); }
    void openSettings();
    void closeSettings();
    bool inSettings() const { return inSettings_; }
    // A short status line at the foot of the settings window ("Updating forecast..."); blank normally.
    void setSettingsFooter(const std::string& text);
    // About screen, reached from settings: diagnostics from the firmware, plus credits and the data
    // attribution. Back returns to settings.
    void openAbout();
    void closeAbout();
    bool inAbout() const { return inAbout_; }
    // The list of every active alert, opened by tapping the alert bar. Done or 30 s untouched closes it, and it
    // closes by itself when the alerts clear; a changed set of alerts redraws it.
    void openAlertList();
    void closeAlertList();
    bool inAlertList() const { return inAlertList_; }
    void redraw();  // repaint the active screen, e.g. after something drew over it directly

    // Where an icon is read from: the chosen set's folder, or the classic set's if the chosen one
    // lacks that file (a hand-made set need not supply every icon).
    std::string iconPath(const char* name, int size) const;

    View view() const { return views_.current(); }
    void setView(View v, bool animate);

private:
    // Widgets of the screen on display; rebuilt on every navigation.
    struct Widgets {
        lv_obj_t* clock = nullptr;
        lv_obj_t* status = nullptr;
        // Daily
        lv_obj_t *icon = nullptr, *temp = nullptr, *cond = nullptr, *hilo = nullptr;
        lv_obj_t* sunLine = nullptr;
        lv_obj_t* indoorLine = nullptr;
        lv_obj_t *feels = nullptr, *humidity = nullptr, *wind = nullptr, *rain = nullptr;
        // Hourly columns / weekly rows
        struct Cell {
            lv_obj_t *label = nullptr, *icon = nullptr, *a = nullptr, *b = nullptr, *c = nullptr;
        };
        Cell cells[8];
    };
    static constexpr int kHourCols = 8;
    static constexpr int kWeekRows = 7;

    struct SettingsWidgets {
        lv_obj_t *units = nullptr, *sound = nullptr, *clock24 = nullptr;
        lv_obj_t *iconMinus = nullptr, *iconPlus = nullptr, *iconLabel = nullptr;
        lv_obj_t *startMinus = nullptr, *startPlus = nullptr, *startLabel = nullptr;
        lv_obj_t *endMinus = nullptr, *endPlus = nullptr, *endLabel = nullptr;
        lv_obj_t *maxSlider = nullptr, *maxLabel = nullptr, *minSlider = nullptr, *minLabel = nullptr;
        lv_obj_t *done = nullptr, *recal = nullptr, *footer = nullptr;
        lv_obj_t *about = nullptr, *aboutBack = nullptr;
    };

    lv_obj_t* buildSettingsScreen();
    lv_obj_t* buildAboutScreen();
    lv_obj_t* buildAlertListScreen();
    static void onAlertBar(lv_event_t* e);
    static void onAlertListDone(lv_event_t* e);
    static void alertListTimerThunk(lv_timer_t* t);
    void buildGear(lv_obj_t* scr);
    void refreshSettingsLabels();
    void onSettingsEvent(lv_event_t* e);
    static void settingsEventThunk(lv_event_t* e);
    static void settingsTimerThunk(lv_timer_t* t);
    static void onGear(lv_event_t* e);

    lv_obj_t* buildScreen(View v);
    void buildChrome(lv_obj_t* scr);
    void buildStormBanner(lv_obj_t* scr);
    void buildAlertBar(lv_obj_t* scr);
    void buildDaily(lv_obj_t* scr);
    void buildHourly(lv_obj_t* scr);
    void buildWeekly(lv_obj_t* scr);
    void buildSun(lv_obj_t* scr);
    void fillDaily();
    void fillHourly();
    void fillWeekly();
    void fillSun();
    void fillIndoorLine();
    void fillSunLine();
    void load(View v, lv_scr_load_anim_t anim, uint32_t ms);
    static void applyBackground(lv_obj_t* scr, const char* icon);
    void navigate(int dir);
    static void onPress(lv_event_t* e);
    static void onRelease(lv_event_t* e);

    Config cfg_;
    std::string assetRoot_;
    ViewState views_;
    Widgets w_;
    Forecast fc_;
    bool haveForecast_ = false;
    std::string status_;
    std::string place_ = "Weather";
    bool placeTappable_ = false;
    int placeTapW_ = 0;                 // width of the tap area on the screen on display
    std::function<void()> placeHook_;
    AlertBanner alert_;
    int64_t nowUtc_ = 0;
    bool indoorValid_ = false;
    double indoorC_ = 0, indoorHum_ = 0;
    lv_point_t pressAt_ = {0, 0};
    SettingsWidgets sw_;
    SettingsHooks hooks_;
    std::vector<std::string> iconSets_;
    bool inSettings_ = false;
    bool inAbout_ = false;  // a sub-screen of settings: inSettings_ stays true
    lv_timer_t* settingsTimer_ = nullptr;
    bool inAlertList_ = false;
    lv_timer_t* alertListTimer_ = nullptr;
};

}  // namespace ws
