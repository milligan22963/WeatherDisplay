#include "ws/ui.h"

#include "ws/indoor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace ws {
namespace {

const char* kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* kDegree = "\xC2\xB0";

constexpr uint32_t kWhite = 0xFFFFFF;
constexpr uint32_t kSoft = 0xD6DEE8;    // secondary text
constexpr uint32_t kDim = 0xA9B6C6;     // captions
constexpr uint32_t kRainBlue = 0x8CD0FF;
constexpr int kSwipePx = 40;
constexpr uint32_t kSlideMs = 250;

struct Sky {
    const char* icon;
    uint32_t top, bottom;
};

// Background gradient follows the current condition's icon.
const Sky kSkies[] = {
    {"clear-day", 0x1C5FB0, 0x5AA9E6},   {"clear-night", 0x0B1530, 0x1F2F5C},
    {"partly-day", 0x2F6C9E, 0x7FA6C4},  {"partly-night", 0x121B33, 0x2C3C62},
    {"cloudy", 0x4A5563, 0x7A8594},      {"fog", 0x5C6670, 0x8E979F},
    {"drizzle", 0x2C3A4D, 0x4E6078},     {"rain", 0x26323F, 0x465870},
    {"snow", 0x56677C, 0xA9B8C9},        {"thunder", 0x1E1B33, 0x3D3558},
    {"freezing-rain", 0x34495E, 0x8CA6BC}, {"hail", 0x232A44, 0x4B5A7C},
};

// Keeps taps and swipes landing on the screen object rather than a child.
lv_obj_t* inert(lv_obj_t* o) {
    lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, uint32_t color, lv_opa_t opa, int radius) {
    lv_obj_t* o = inert(lv_obj_create(parent));
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    return o;
}

// Label at (x, y). width > 0 fixes the width so `align` can centre or right-align the text.
lv_obj_t* text(lv_obj_t* parent, const lv_font_t* font, uint32_t color, int x, int y, int width = 0,
               lv_text_align_t align = LV_TEXT_ALIGN_LEFT, const char* initial = "") {
    lv_obj_t* l = inert(lv_label_create(parent));
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, initial);
    if (width > 0) {
        lv_obj_set_width(l, width);
        lv_obj_set_style_text_align(l, align, 0);
    }
    lv_obj_set_pos(l, x, y);
    return l;
}

lv_obj_t* image(lv_obj_t* parent, int x, int y) {
    lv_obj_t* i = inert(lv_img_create(parent));
    lv_obj_set_pos(i, x, y);
    return i;
}

void clockText(char* buf, size_t n, int64_t utc, int offset, bool h24) {
    int h = localHour(utc, offset);
    int m = (int)((((utc + offset) / 60) % 60 + 60) % 60);
    if (h24) snprintf(buf, n, "%02d:%02d", h, m);
    else snprintf(buf, n, "%d:%02d %s", h % 12 == 0 ? 12 : h % 12, m, h < 12 ? "AM" : "PM");
}

// Temperature rounded to whole degrees, with the degree sign.
void formatTemp(char* buf, size_t n, double t) {
    snprintf(buf, n, "%d%s", (int)std::lround(t), kDegree);
}

bool isDaytime(int hour) { return hour >= 6 && hour < 20; }

constexpr uint32_t kAccent = 0x2F80ED;
constexpr uint32_t kSettingsBg = 0x14202E;
constexpr uint32_t kControlBg = 0x506A86;      // lighter than the window so controls stand out on a dim LCD
constexpr uint32_t kControlBorder = 0x8DA4BD;
constexpr uint32_t kSettingsIdleMs = 30000;  // the settings window closes itself after this long untouched
const char* kUnitsMap[] = {"Imperial", "Metric", ""};

const char* hourText(int h, char* buf, size_t n, bool h24) {
    if (h24) snprintf(buf, n, "%02d:00", h);
    else snprintf(buf, n, "%d %s", h % 12 == 0 ? 12 : h % 12, h < 12 ? "AM" : "PM");
    return buf;
}

lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* label, const lv_font_t* font) {
    lv_obj_t* b = lv_btn_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(kControlBg), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(kControlBorder), 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* l = inert(lv_label_create(b));
    lv_label_set_text(l, label);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(kWhite), 0);
    lv_obj_center(l);
    return b;
}

}  // namespace

namespace {
bool fileExists(const std::string& path) {
    lv_fs_file_t f;
    if (lv_fs_open(&f, path.c_str(), LV_FS_MODE_RD) != LV_FS_RES_OK) return false;
    lv_fs_close(&f);
    return true;
}
}  // namespace

std::string Ui::iconPath(const char* name, int size) const {
    std::string file = std::string("/") + name + "-" + std::to_string(size) + ".png";
    std::string chosen = assetRoot_ + "/icons/" + cfg_.iconSet + file;
    if (cfg_.iconSet == "classic" || fileExists(chosen)) return chosen;
    return assetRoot_ + "/icons/classic" + file;
}

void Ui::applyBackground(lv_obj_t* scr, const char* icon) {
    const Sky* sky = &kSkies[4];  // cloudy, if the icon name is unknown
    for (const Sky& k : kSkies)
        if (std::strcmp(k.icon, icon) == 0) sky = &k;
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(sky->top), 0);
    lv_obj_set_style_bg_grad_color(scr, lv_color_hex(sky->bottom), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
}

void Ui::setPlace(const std::string& name, bool tappable) {
    place_ = name.empty() ? "Weather" : name;
    placeTappable_ = tappable;
}

void Ui::begin(const Config& cfg, const std::string& assetRoot) {
    cfg_ = cfg;
    place_ = cfg.place.empty() ? "Weather" : cfg.place;
    assetRoot_ = assetRoot;
    lv_scr_load(buildScreen(views_.current()));
}

lv_obj_t* Ui::buildScreen(View v) {
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, onPress, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(scr, onRelease, LV_EVENT_RELEASED, this);

    w_ = Widgets();
    const char* icon = "clear-night";
    if (haveForecast_) icon = describeCode(fc_.current.code, fc_.current.isDay).icon;
    applyBackground(scr, icon);

    buildChrome(scr);
    switch (v) {
        case View::Daily: buildDaily(scr); fillDaily(); break;
        case View::Hourly: buildHourly(scr); fillHourly(); break;
        case View::Weekly: buildWeekly(scr); fillWeekly(); break;
        case View::Sun: buildSun(scr); fillSun(); break;
    }
    if (haveForecast_) setClock(nowUtc_);
    setStatus(status_);
    return scr;
}

void Ui::buildChrome(lv_obj_t* scr) {
    // The thunder pill sits between the place and the clock, so a long name gives way to it.
    bool pill = haveForecast_ && !alert_.active && stormOutlook(fc_).active;
    const int arrowRoom = placeTappable_ ? 22 : 0;  // the down arrow after the name
    const int maxW = (pill ? layout::kStormPillX - 16 - 6 : 260) - arrowRoom;
    lv_point_t size;
    lv_txt_get_size(&size, place_.c_str(), &lv_font_montserrat_20, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int nameW = std::min<int>(size.x + 2, maxW);
    lv_obj_t* placeLabel = text(scr, &lv_font_montserrat_20, kWhite, 16, 10, nameW, LV_TEXT_ALIGN_LEFT, place_.c_str());
    lv_obj_set_height(placeLabel, 24);
    lv_label_set_long_mode(placeLabel, LV_LABEL_LONG_DOT);
    if (placeTappable_) text(scr, &lv_font_montserrat_14, kSoft, 16 + nameW + 6, 14, 0, LV_TEXT_ALIGN_LEFT, LV_SYMBOL_DOWN);
    placeTapW_ = placeTappable_ ? 16 + nameW + arrowRoom + 10 : 0;
    w_.clock = text(scr, &lv_font_montserrat_20, kSoft, kScreenW - 16 - 150, 10, 150, LV_TEXT_ALIGN_RIGHT);
    w_.status = text(scr, &lv_font_montserrat_14, kDim, 16, kScreenH - 24, 180);  // the dots start at x=204
    lv_label_set_long_mode(w_.status, LV_LABEL_LONG_DOT);  // an error message must not wrap into the page dots
    lv_obj_set_height(w_.status, 18);
    for (int i = 0; i < kViewCount; i++) {
        bool active = i == (int)views_.current();
        box(scr, layout::kDotsCenterX + (2 * i - (kViewCount - 1)) * 9 - 4, kScreenH - 20, 8, 8, kWhite, active ? LV_OPA_COVER : LV_OPA_30, 4);
    }
    // Built last so it sits on top of the status line and page dots. An NWS alert outranks the
    // forecast-derived storm pill, but the gear stays: the bar stops short of it.
    if (alert_.active) {
        buildAlertBar(scr);
    } else if (haveForecast_) {
        buildStormBanner(scr);
    }
    buildGear(scr);
}

// A pill at the top, between the place and the clock, on every screen while thunder is forecast: red when it's here,
// amber when it's coming. Bold colour on purpose; it should be readable across a kitchen.
void Ui::buildStormBanner(lv_obj_t* scr) {
    StormOutlook s = stormOutlook(fc_);
    if (!s.active) return;
    char buf[32];
    if (s.now) snprintf(buf, sizeof(buf), "THUNDER NOW");
    else if (s.minutes == 0) snprintf(buf, sizeof(buf), "THUNDER THIS HOUR");
    else if (s.minutes < 90) snprintf(buf, sizeof(buf), "THUNDER IN ~%d MIN", (s.minutes + 2) / 5 * 5);
    else snprintf(buf, sizeof(buf), "THUNDER IN ~%d H", (s.minutes + 30) / 60);
    const int w = layout::kStormPillW, x = layout::kStormPillX, y = 7;
    box(scr, x, y, w, 26, s.now ? 0xC62828 : 0xF5A623, LV_OPA_COVER, 13);
    lv_obj_t* label = text(scr, &lv_font_montserrat_16, s.now ? kWhite : 0x2B1B00, x, y + 3, w, LV_TEXT_ALIGN_CENTER, buf);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);  // never wrap out of the pill
}

// Full-width bar for an active National Weather Service alert: red for a warning, amber for
// a watch. It covers the status line and page dots on purpose.
void Ui::buildAlertBar(lv_obj_t* scr) {
    const int x = layout::kAlertBarX, y = layout::kAlertBarY, w = layout::kAlertBarW, h = layout::kAlertBarH;
    // Unlike box(), the bar stays clickable: a tap opens the list of every active alert.
    lv_obj_t* bar = lv_obj_create(scr);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(bar, x, y);
    lv_obj_set_size(bar, w, h);
    lv_obj_set_style_bg_color(bar, lv_color_hex(alert_.warning ? 0xC62828 : 0xF5A623), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_radius(bar, 15, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_t* label = inert(lv_label_create(bar));
    lv_label_set_text(label, alert_.text.c_str());
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(alert_.warning ? kWhite : 0x2B1B00), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(label, w);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_event_cb(bar, onAlertBar, LV_EVENT_CLICKED, this);
}

void Ui::buildDaily(lv_obj_t* scr) {
    w_.icon = image(scr, 28, 50);
    w_.temp = text(scr, &lv_font_montserrat_48, kWhite, 144, 46, 0, LV_TEXT_ALIGN_LEFT, "--");
    w_.cond = text(scr, &lv_font_montserrat_24, kWhite, 144, 104, 320);
    w_.hilo = text(scr, &lv_font_montserrat_20, kSoft, 144, 140, 320);
    w_.sunLine = text(scr, &lv_font_montserrat_16, kDim, kScreenW - 16 - 200, 36, 200, LV_TEXT_ALIGN_RIGHT);
    w_.indoorLine = text(scr, &lv_font_montserrat_16, kDim, kScreenW - 16 - 200, 58, 200, LV_TEXT_ALIGN_RIGHT);

    struct Tile {
        const char* caption;
        lv_obj_t** value;
    };
    Tile tiles[4] = {{"FEELS LIKE", &w_.feels},
                     {"HUMIDITY", &w_.humidity},
                     {cfg_.metric ? "WIND km/h" : "WIND mph", &w_.wind},
                     {"RAIN", &w_.rain}};
    for (int i = 0; i < 4; i++) {
        int x = 16 + i * 116;
        // The boxes end at y=262, clear of the gear (which starts at y=278) beside the last one.
        const int top = 182;
        box(scr, x, top, 100, 80, 0x000000, LV_OPA_30, 12);
        text(scr, &lv_font_montserrat_14, kDim, x, top + 12, 100, LV_TEXT_ALIGN_CENTER, tiles[i].caption);
        *tiles[i].value = text(scr, &lv_font_montserrat_28, kWhite, x, top + 36, 100, LV_TEXT_ALIGN_CENTER, "--");
    }
}

void Ui::buildHourly(lv_obj_t* scr) {
    text(scr, &lv_font_montserrat_16, kDim, 16, 44, 300, LV_TEXT_ALIGN_LEFT, "NEXT 8 HOURS");
    const int colW = kScreenW / kHourCols;
    for (int i = 0; i < kHourCols; i++) {
        int x = i * colW;
        if (i % 2 == 0) box(scr, x, 72, colW, 200, 0x000000, LV_OPA_20, 0);
        Widgets::Cell& c = w_.cells[i];
        c.label = text(scr, &lv_font_montserrat_16, kSoft, x, 84, colW, LV_TEXT_ALIGN_CENTER);
        c.icon = image(scr, x + (colW - 48) / 2, 112);
        c.a = text(scr, &lv_font_montserrat_24, kWhite, x, 172, colW, LV_TEXT_ALIGN_CENTER, "--");
        c.b = text(scr, &lv_font_montserrat_16, kRainBlue, x, 216, colW, LV_TEXT_ALIGN_CENTER);
    }
}

void Ui::buildWeekly(lv_obj_t* scr) {
    const int rowH = 32;  // 7 rows end at y=266, leaving the gear (bottom right) clear
    for (int i = 0; i < kWeekRows; i++) {
        int y = 42 + i * rowH;
        if (i % 2 == 0) box(scr, 8, y, kScreenW - 16, rowH, 0x000000, LV_OPA_20, 8);
        Widgets::Cell& c = w_.cells[i];
        c.label = text(scr, &lv_font_montserrat_20, kWhite, 20, y + 5, 70);
        c.icon = image(scr, 98, y);
        // a = condition, b = rain chance, c = "hi" ; the low is the sibling label below
        c.a = text(scr, &lv_font_montserrat_16, kSoft, 140, y + 7, 150);
        c.b = text(scr, &lv_font_montserrat_16, kRainBlue, 290, y + 7, 60, LV_TEXT_ALIGN_RIGHT);
        c.c = text(scr, &lv_font_montserrat_20, kWhite, 366, y + 5, 52, LV_TEXT_ALIGN_RIGHT);
        text(scr, &lv_font_montserrat_20, kDim, 420, y + 5, 52, LV_TEXT_ALIGN_RIGHT, "");
    }
}

// "Indoor 72F  41%": blank until a sensor has answered.
void Ui::fillIndoorLine() {
    if (!w_.indoorLine) return;
    if (!indoorValid_) {
        lv_label_set_text(w_.indoorLine, "");
        return;
    }
    char buf[40];
    snprintf(buf, sizeof(buf), "Indoor %d%s%s  %d%%",
             (int)std::lround(indoorDisplayTemp(indoorC_, cfg_.indoorOffsetC, cfg_.metric)), kDegree,
             cfg_.metric ? "C" : "F", (int)std::lround(indoorHum_));
    lv_label_set_text(w_.indoorLine, buf);
}

void Ui::setIndoor(bool valid, double tempC, double humidityPct) {
    indoorValid_ = valid;
    indoorC_ = tempC;
    indoorHum_ = humidityPct;
    fillIndoorLine();
}

// "Sunrise 6:48 AM" or "Sunset 4:52 PM": whichever is next. Blank when the data has none.
void Ui::fillSunLine() {
    if (!w_.sunLine) return;
    SunEvent e = nextSunEvent(fc_, nowUtc_);
    if (!e.valid) {
        lv_label_set_text(w_.sunLine, "");
        return;
    }
    char t[16], buf[32];
    clockText(t, sizeof(t), e.time, fc_.utcOffsetSeconds, cfg_.clock24);
    snprintf(buf, sizeof(buf), "%s %s", e.rising ? "Sunrise" : "Sunset", t);
    lv_label_set_text(w_.sunLine, buf);
}

void Ui::buildSun(lv_obj_t* scr) {
    const int rowH = 29, top = 62;  // rows end at y=265, clear of the gear
    text(scr, &lv_font_montserrat_14, kDim, 110, 42, 90, LV_TEXT_ALIGN_RIGHT, "SUNRISE");
    text(scr, &lv_font_montserrat_14, kDim, 200, 42, 90, LV_TEXT_ALIGN_RIGHT, "SUNSET");
    text(scr, &lv_font_montserrat_14, kDim, 296, 42, 96, LV_TEXT_ALIGN_RIGHT, "DAYLIGHT");
    text(scr, &lv_font_montserrat_14, kDim, 400, 42, 72, LV_TEXT_ALIGN_RIGHT, "CHANGE");
    for (int i = 0; i < kWeekRows; i++) {
        int y = top + i * rowH;
        if (i % 2 == 0) box(scr, 8, y, kScreenW - 16, rowH, 0x000000, LV_OPA_20, 8);
        Widgets::Cell& c = w_.cells[i];
        c.label = text(scr, &lv_font_montserrat_20, kWhite, 20, y + 3, 80);
        c.a = text(scr, &lv_font_montserrat_20, kWhite, 110, y + 3, 90, LV_TEXT_ALIGN_RIGHT);
        c.b = text(scr, &lv_font_montserrat_20, kWhite, 200, y + 3, 90, LV_TEXT_ALIGN_RIGHT);
        c.c = text(scr, &lv_font_montserrat_20, kSoft, 296, y + 3, 96, LV_TEXT_ALIGN_RIGHT);
        lv_label_set_long_mode(c.c, LV_LABEL_LONG_CLIP);
        c.icon = text(scr, &lv_font_montserrat_16, kDim, 400, y + 5, 72, LV_TEXT_ALIGN_RIGHT);  // the change
    }
}

void Ui::fillSun() {
    if (!haveForecast_) return;
    char buf[32];
    for (int i = 0; i < kWeekRows && i < (int)fc_.daily.size(); i++) {
        const DayPoint& d = fc_.daily[i];
        Widgets::Cell& c = w_.cells[i];
        lv_label_set_text(c.label, i == 0 ? "Today" : kDays[localWeekday(d.time, fc_.utcOffsetSeconds)]);
        int len = daylightSeconds(d);
        if (len == 0) {  // polar day or night: no times to show
            lv_label_set_text(c.a, "--");
            lv_label_set_text(c.b, "--");
            lv_label_set_text(c.c, "--");
            lv_label_set_text(c.icon, "");
            continue;
        }
        clockText(buf, sizeof(buf), d.sunrise, fc_.utcOffsetSeconds, cfg_.clock24);
        lv_label_set_text(c.a, buf);
        clockText(buf, sizeof(buf), d.sunset, fc_.utcOffsetSeconds, cfg_.clock24);
        lv_label_set_text(c.b, buf);
        snprintf(buf, sizeof(buf), "%dh %02dm", len / 3600, len / 60 % 60);
        lv_label_set_text(c.c, buf);
        int prev = i > 0 ? daylightSeconds(fc_.daily[i - 1]) : 0;
        if (prev == 0) {
            lv_label_set_text(c.icon, "");
        } else {
            int diff = len - prev;
            int a = diff < 0 ? -diff : diff;
            snprintf(buf, sizeof(buf), "%c%dm %02ds", diff < 0 ? '-' : '+', a / 60, a % 60);
            lv_label_set_text(c.icon, buf);
        }
    }
}

void Ui::fillDaily() {
    if (!haveForecast_) return;
    char buf[48];
    const Current& c = fc_.current;
    Condition cond = describeCode(c.code, c.isDay);

    fillSunLine();
    fillIndoorLine();
    lv_img_set_src(w_.icon, iconPath(cond.icon, 96).c_str());
    snprintf(buf, sizeof(buf), "%d%s%s", (int)std::lround(c.temp), kDegree, cfg_.metric ? "C" : "F");
    lv_label_set_text(w_.temp, buf);
    lv_label_set_text(w_.cond, cond.text);
    if (!fc_.daily.empty()) {
        char hi[16], lo[16];
        formatTemp(hi, sizeof(hi), fc_.daily[0].high);
        formatTemp(lo, sizeof(lo), fc_.daily[0].low);
        snprintf(buf, sizeof(buf), "High %s   Low %s", hi, lo);
        lv_label_set_text(w_.hilo, buf);
        snprintf(buf, sizeof(buf), "%d%%", rainChanceRestOfToday(fc_));
        lv_label_set_text(w_.rain, buf);
    }
    formatTemp(buf, sizeof(buf), c.feelsLike);
    lv_label_set_text(w_.feels, buf);
    snprintf(buf, sizeof(buf), "%d%%", (int)std::lround(c.humidity));
    lv_label_set_text(w_.humidity, buf);
    snprintf(buf, sizeof(buf), "%d", (int)std::lround(c.windSpeed));
    lv_label_set_text(w_.wind, buf);
}

void Ui::fillHourly() {
    if (!haveForecast_) return;
    char buf[32];
    for (int i = 0; i < kHourCols && i < (int)fc_.hourly.size(); i++) {
        const HourPoint& h = fc_.hourly[i];
        Widgets::Cell& c = w_.cells[i];
        int hour = localHour(h.time, fc_.utcOffsetSeconds);
        if (i == 0) snprintf(buf, sizeof(buf), "Now");
        else hourText(hour, buf, sizeof(buf), cfg_.clock24);
        lv_label_set_text(c.label, buf);
        lv_img_set_src(c.icon, iconPath(describeCode(h.code, isDaytime(hour)).icon, 48).c_str());
        formatTemp(buf, sizeof(buf), h.temp);
        lv_label_set_text(c.a, buf);
        snprintf(buf, sizeof(buf), "%d%%", h.precipProb);
        lv_label_set_text(c.b, buf);
    }
}

void Ui::fillWeekly() {
    if (!haveForecast_) return;
    char buf[32];
    for (int i = 0; i < kWeekRows && i < (int)fc_.daily.size(); i++) {
        const DayPoint& d = fc_.daily[i];
        Widgets::Cell& c = w_.cells[i];
        lv_label_set_text(c.label, i == 0 ? "Today" : kDays[localWeekday(d.time, fc_.utcOffsetSeconds)]);
        Condition dc = describeCode(d.code, true);
        lv_img_set_src(c.icon, iconPath(dc.icon, 32).c_str());
        lv_label_set_text(c.a, dc.text);
        snprintf(buf, sizeof(buf), "%d%%", d.precipProb);
        lv_label_set_text(c.b, buf);
        formatTemp(buf, sizeof(buf), d.high);
        lv_label_set_text(c.c, buf);
        // The low sits right after the high label in the child order (see buildWeekly).
        lv_obj_t* lo = lv_obj_get_child(lv_obj_get_parent(c.c), lv_obj_get_index(c.c) + 1);
        formatTemp(buf, sizeof(buf), d.low);
        lv_label_set_text(lo, buf);
    }
}

void Ui::showForecast(const Forecast& f, int64_t nowUtc) {
    fc_ = f;
    haveForecast_ = true;
    nowUtc_ = nowUtc;
    // Rebuild the visible screen in place: its background follows the new condition. While the
    // settings window is open the data waits; closing it rebuilds from the stored forecast.
    if (!inSettings_ && !inAlertList_) load(views_.current(), LV_SCR_LOAD_ANIM_NONE, 0);
}

void Ui::setClock(int64_t nowUtc) {
    nowUtc_ = nowUtc;
    if (!haveForecast_ || !w_.clock) return;
    char buf[16];
    clockText(buf, sizeof(buf), nowUtc, fc_.utcOffsetSeconds, cfg_.clock24);
    lv_label_set_text(w_.clock, buf);
    fillSunLine();  // the next sun event changes as the day goes by
}

void Ui::setAlert(const AlertBanner& banner) {
    if (banner == alert_) return;
    alert_ = banner;
    if (inAlertList_) {
        if (banner.active) lv_scr_load_anim(buildAlertListScreen(), LV_SCR_LOAD_ANIM_NONE, 0, 0, true);  // the set changed
        else closeAlertList();                                                                              // all clear
        return;
    }
    if (inSettings_) {
        if (banner.active) closeSettings();  // a warning takes the screen
        return;
    }
    load(views_.current(), LV_SCR_LOAD_ANIM_NONE, 0);
}

void Ui::setStatus(const std::string& t) {
    status_ = t;
    if (w_.status) lv_label_set_text(w_.status, t.c_str());
}

// Builds the screen for v and swaps to it; LVGL deletes the old one when the swap is done.
void Ui::load(View v, lv_scr_load_anim_t anim, uint32_t ms) {
    // Decoded icons stay cached until evicted, and LVGL's cache is bounded by entry count, not
    // bytes: browsing the views piled them up until a decode ran out of memory ("No data"). Each
    // screen rebuild starts clean; the old screen's icons re-decode once during the slide.
    lv_img_cache_invalidate_src(nullptr);
    views_.select(v);
    lv_scr_load_anim(buildScreen(v), anim, ms, 0, true);
}

void Ui::setView(View v, bool animate) {
    if (v == views_.current()) return;
    bool forward = (int)v > (int)views_.current();
    load(v, animate ? (forward ? LV_SCR_LOAD_ANIM_MOVE_LEFT : LV_SCR_LOAD_ANIM_MOVE_RIGHT) : LV_SCR_LOAD_ANIM_NONE,
         animate ? kSlideMs : 0);
}

void Ui::navigate(int dir) {
    // Slide the way the user swiped, even when the views wrap around.
    View v = static_cast<View>(((int)views_.current() + (dir > 0 ? 1 : kViewCount - 1)) % kViewCount);
    load(v, dir > 0 ? LV_SCR_LOAD_ANIM_MOVE_LEFT : LV_SCR_LOAD_ANIM_MOVE_RIGHT, kSlideMs);
}

// Swipes and taps are told apart here rather than with LVGL's gesture event, so a swipe
// can't also register as a tap: the resistive panel's contact point jitters, and the
// decision is made once, on release.
void Ui::onPress(lv_event_t* e) {
    Ui* ui = static_cast<Ui*>(lv_event_get_user_data(e));
    lv_indev_get_point(lv_indev_get_act(), &ui->pressAt_);
}

void Ui::onRelease(lv_event_t* e) {
    Ui* ui = static_cast<Ui*>(lv_event_get_user_data(e));
    lv_point_t p;
    lv_indev_get_point(lv_indev_get_act(), &p);
    int dx = p.x - ui->pressAt_.x;
    // A tap on the place name switches place; it must not also count as a "left third" tap.
    if (std::abs(dx) < kSwipePx && ui->placeTappable_ && ui->placeHook_ && ui->pressAt_.y < layout::kPlaceTapH &&
        ui->pressAt_.x < ui->placeTapW_) {
        ui->placeHook_();
        return;
    }
    if (std::abs(dx) >= kSwipePx) ui->navigate(dx < 0 ? 1 : -1);   // swipe left = next
    else ui->navigate(p.x < kScreenW / 3 ? -1 : 1);                // tap: left edge back, else next
}

// ── Alert list ───────────────────────────────────────────────────────────────────────────

void Ui::onAlertBar(lv_event_t* e) {
    static_cast<Ui*>(lv_event_get_user_data(e))->openAlertList();
}

void Ui::onAlertListDone(lv_event_t* e) {
    static_cast<Ui*>(lv_event_get_user_data(e))->closeAlertList();
}

void Ui::openAlertList() {
    if (inAlertList_ || inSettings_ || !alert_.active) return;
    inAlertList_ = true;
    lv_img_cache_invalidate_src(nullptr);
    lv_scr_load_anim(buildAlertListScreen(), LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, true);
    alertListTimer_ = lv_timer_create(alertListTimerThunk, 1000, this);
}

void Ui::closeAlertList() {
    if (!inAlertList_) return;
    inAlertList_ = false;
    if (alertListTimer_) {
        lv_timer_del(alertListTimer_);
        alertListTimer_ = nullptr;
    }
    load(views_.current(), LV_SCR_LOAD_ANIM_FADE_ON, 150);
}

// Like the settings window, nobody leaves this open: it closes after 30 s without a touch.
void Ui::alertListTimerThunk(lv_timer_t* t) {
    Ui* ui = static_cast<Ui*>(t->user_data);
    if (lv_disp_get_inactive_time(nullptr) >= kSettingsIdleMs) ui->closeAlertList();
}

lv_obj_t* Ui::buildAlertListScreen() {
    using namespace layout;
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(kSettingsBg), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    w_ = Widgets();  // the old screen's widgets are about to be deleted

    text(scr, &lv_font_montserrat_24, kWhite, 16, 8, 200, LV_TEXT_ALIGN_LEFT, "Alerts");
    lv_obj_t* done = button(scr, kDoneX, kDoneY, kDoneW, kDoneH, "Done", &lv_font_montserrat_20);
    lv_obj_add_event_cb(done, onAlertListDone, LV_EVENT_CLICKED, this);

    // A banner built without a list (older callers) still shows its one line.
    std::vector<AlertEntry> rows = alert_.items;
    if (rows.empty()) rows.push_back({alert_.text, alert_.warning});
    int y = kAlertRowY;
    for (const AlertEntry& r : rows) {
        box(scr, 16, y, kScreenW - 32, kAlertRowH, 0x1F3044, LV_OPA_COVER, 8);  // a quiet panel: these rows are not buttons
        box(scr, 16, y, 10, kAlertRowH, r.warning ? 0xC62828 : 0xF5A623, LV_OPA_COVER, 5);
        lv_obj_t* l = text(scr, &lv_font_montserrat_20, kWhite, 38, y + 7, kScreenW - 32 - 34, LV_TEXT_ALIGN_LEFT,
                           r.text.c_str());
        lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);  // a long event name must not wrap into the next row
        y += kAlertRowStep;
    }
    if (alert_.hidden > 0) {
        char more[24];
        snprintf(more, sizeof(more), "+%d more", alert_.hidden);
        text(scr, &lv_font_montserrat_16, kDim, 16, y + 2, 200, LV_TEXT_ALIGN_LEFT, more);
    }
    return scr;
}

// ── Settings window ──────────────────────────────────────────────────────────────────────

void Ui::buildGear(lv_obj_t* scr) {
    // Unlike box(), this one stays clickable. 40 px: a fingertip on a resistive panel is not precise.
    lv_obj_t* g = lv_obj_create(scr);
    lv_obj_clear_flag(g, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(g, layout::kGearX, layout::kGearY);
    lv_obj_set_size(g, layout::kGearSize, layout::kGearSize);
    lv_obj_set_style_bg_color(g, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_30, 0);
    lv_obj_set_style_border_width(g, 0, 0);
    lv_obj_set_style_radius(g, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(g, 0, 0);
    lv_obj_t* l = inert(lv_label_create(g));
    lv_label_set_text(l, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(kSoft), 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(g, onGear, LV_EVENT_CLICKED, this);
}

void Ui::onGear(lv_event_t* e) {
    static_cast<Ui*>(lv_event_get_user_data(e))->openSettings();
}

void Ui::openSettings() {
    if (inSettings_) return;
    inSettings_ = true;
    iconSets_ = hooks_.iconSets ? hooks_.iconSets() : std::vector<std::string>();
    lv_img_cache_invalidate_src(nullptr);
    lv_scr_load_anim(buildSettingsScreen(), LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, true);
    settingsTimer_ = lv_timer_create(settingsTimerThunk, 1000, this);
}

void Ui::closeSettings() {
    if (!inSettings_) return;
    inSettings_ = false;
    if (settingsTimer_) {
        lv_timer_del(settingsTimer_);
        settingsTimer_ = nullptr;
    }
    sw_ = SettingsWidgets();
    inAbout_ = false;  // closing settings from the About screen (idle, or a warning) leaves both
    load(views_.current(), LV_SCR_LOAD_ANIM_FADE_ON, 150);
}

void Ui::openAbout() {
    if (!inSettings_ || inAbout_) return;
    inAbout_ = true;
    lv_scr_load_anim(buildAboutScreen(), LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, true);
}

void Ui::closeAbout() {
    if (!inAbout_) return;
    inAbout_ = false;
    lv_scr_load_anim(buildSettingsScreen(), LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, true);
}

// Nobody leaves a settings window open on a kitchen counter: close after 30 s without a touch.
void Ui::settingsTimerThunk(lv_timer_t* t) {
    Ui* ui = static_cast<Ui*>(t->user_data);
    if (lv_disp_get_inactive_time(nullptr) >= kSettingsIdleMs) ui->closeSettings();
}

void Ui::setSettingsFooter(const std::string& t) {
    if (sw_.footer) lv_label_set_text(sw_.footer, t.c_str());
}

void Ui::redraw() {
    lv_obj_invalidate(lv_scr_act());
}

void Ui::refreshSettingsLabels() {
    char buf[16];
    if (sw_.startLabel) lv_label_set_text(sw_.startLabel, hourText(cfg_.nightStartHour, buf, sizeof(buf), cfg_.clock24));
    if (sw_.endLabel) lv_label_set_text(sw_.endLabel, hourText(cfg_.nightEndHour, buf, sizeof(buf), cfg_.clock24));
    if (sw_.iconLabel) lv_label_set_text(sw_.iconLabel, cfg_.iconSet.c_str());
    snprintf(buf, sizeof(buf), "%d%%", cfg_.maxBrightness);
    if (sw_.maxLabel) lv_label_set_text(sw_.maxLabel, buf);
    snprintf(buf, sizeof(buf), "%d%%", cfg_.minBrightness);
    if (sw_.minLabel) lv_label_set_text(sw_.minLabel, buf);
}

lv_obj_t* Ui::buildSettingsScreen() {
    using namespace layout;
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(kSettingsBg), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    w_ = Widgets();  // the forecast screen's widgets are about to be deleted
    sw_ = SettingsWidgets();

    const lv_font_t* f20 = &lv_font_montserrat_20;
    const lv_font_t* f16 = &lv_font_montserrat_16;
    // Row labels sit 5 px down so 20 px text centres in a 32 px row.
    auto caption = [&](int row, const char* label) { text(scr, f20, kWhite, 16, kRowY[row] + 5, 200, LV_TEXT_ALIGN_LEFT, label); };

    text(scr, &lv_font_montserrat_24, kWhite, 16, 8, 200, LV_TEXT_ALIGN_LEFT, "Settings");
    sw_.done = button(scr, kDoneX, kDoneY, kDoneW, kDoneH, "Done", f20);

    // Units: a two-way toggle.
    caption(0, "Units");
    sw_.units = lv_btnmatrix_create(scr);
    lv_obj_set_pos(sw_.units, kUnitsX, kRowY[0]);
    lv_obj_set_size(sw_.units, kUnitsW, kRowH);
    lv_btnmatrix_set_map(sw_.units, kUnitsMap);
    lv_btnmatrix_set_btn_ctrl_all(sw_.units, LV_BTNMATRIX_CTRL_CHECKABLE);
    lv_btnmatrix_set_one_checked(sw_.units, true);
    lv_btnmatrix_set_btn_ctrl(sw_.units, cfg_.metric ? 1 : 0, LV_BTNMATRIX_CTRL_CHECKED);
    lv_obj_set_style_bg_opa(sw_.units, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(sw_.units, 0, 0);
    lv_obj_set_style_pad_all(sw_.units, 0, 0);
    lv_obj_set_style_pad_column(sw_.units, 6, 0);
    lv_obj_set_style_bg_color(sw_.units, lv_color_hex(kControlBg), LV_PART_ITEMS);
    lv_obj_set_style_border_width(sw_.units, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(sw_.units, lv_color_hex(kControlBorder), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(sw_.units, lv_color_hex(kAccent), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED));
    lv_obj_set_style_text_color(sw_.units, lv_color_hex(kWhite), LV_PART_ITEMS);
    lv_obj_set_style_text_font(sw_.units, f16, LV_PART_ITEMS);
    lv_obj_set_style_radius(sw_.units, 8, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(sw_.units, 0, LV_PART_ITEMS);
    lv_obj_add_event_cb(sw_.units, settingsEventThunk, LV_EVENT_VALUE_CHANGED, this);

    // Icon style: step through the sets found on the card. With fewer than two there is nothing
    // to choose, so the arrows are dimmed and inactive.
    caption(1, "Icon style");
    sw_.iconMinus = button(scr, kIconMinusX, kRowY[1], kStepBtnW, kRowH, "<", f20);
    sw_.iconLabel = text(scr, f16, kWhite, kIconMinusX + kStepBtnW, kRowY[1] + 6, kIconPlusX - kIconMinusX - kStepBtnW,
                         LV_TEXT_ALIGN_CENTER);
    sw_.iconPlus = button(scr, kIconPlusX, kRowY[1], kStepBtnW, kRowH, ">", f20);
    for (lv_obj_t* b : {sw_.iconMinus, sw_.iconPlus}) {
        lv_obj_add_event_cb(b, settingsEventThunk, LV_EVENT_CLICKED, this);
        lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
        if (iconSets_.size() < 2) lv_obj_add_state(b, LV_STATE_DISABLED);
    }

    // Alert sound.
    caption(2, "Alert sound");
    // The row also carries the 12/24-hour switch, to keep the window at seven rows.
    auto toggle = [&](lv_obj_t** sw, int x, bool on) {
        *sw = lv_switch_create(scr);
        lv_obj_set_pos(*sw, x, kRowY[2]);
        lv_obj_set_size(*sw, kSwitchW, kRowH);
        if (on) lv_obj_add_state(*sw, LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(*sw, lv_color_hex(kControlBg), LV_PART_MAIN);
        lv_obj_set_style_bg_color(*sw, lv_color_hex(kAccent), (lv_style_selector_t)(LV_PART_INDICATOR | LV_STATE_CHECKED));
        lv_obj_add_event_cb(*sw, settingsEventThunk, LV_EVENT_VALUE_CHANGED, this);
    };
    toggle(&sw_.sound, kSoundSwitchX, cfg_.alertSound);
    text(scr, f20, kWhite, kClockLabelX, kRowY[2] + 5, kClockLabelW, LV_TEXT_ALIGN_RIGHT, "24 hour");
    toggle(&sw_.clock24, kSwitchX, cfg_.clock24);

    // Night hours: two steppers, "start to end".
    caption(3, "Night hours");
    auto stepper = [&](int minusX, int plusX, lv_obj_t** minus, lv_obj_t** plus, lv_obj_t** label) {
        *minus = button(scr, minusX, kRowY[3], kStepBtnW, kRowH, "-", &lv_font_montserrat_24);
        *label = text(scr, f16, kWhite, minusX + kStepBtnW, kRowY[3] + 6, plusX - minusX - kStepBtnW, LV_TEXT_ALIGN_CENTER);
        *plus = button(scr, plusX, kRowY[3], kStepBtnW, kRowH, "+", &lv_font_montserrat_24);
        lv_obj_add_event_cb(*minus, settingsEventThunk, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(*plus, settingsEventThunk, LV_EVENT_CLICKED, this);
    };
    stepper(kStepStartMinusX, kStepStartPlusX, &sw_.startMinus, &sw_.startPlus, &sw_.startLabel);
    text(scr, f16, kDim, kStepStartPlusX + kStepBtnW, kRowY[3] + 6, kStepEndMinusX - kStepStartPlusX - kStepBtnW,
         LV_TEXT_ALIGN_CENTER, "to");
    stepper(kStepEndMinusX, kStepEndPlusX, &sw_.endMinus, &sw_.endPlus, &sw_.endLabel);

    // Brightness limits: sliders that report when the finger lifts.
    auto slider = [&](int row, const char* label, int lo, int hi, int value, lv_obj_t** sl, lv_obj_t** valueLabel) {
        caption(row, label);
        *sl = lv_slider_create(scr);
        lv_obj_set_pos(*sl, kSliderX, kRowY[row] + 10);
        lv_obj_set_size(*sl, kSliderW, 12);
        lv_slider_set_range(*sl, lo, hi);
        lv_slider_set_value(*sl, value, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(*sl, lv_color_hex(kControlBg), LV_PART_MAIN);
        lv_obj_set_style_bg_color(*sl, lv_color_hex(kAccent), LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(*sl, lv_color_hex(kWhite), LV_PART_KNOB);
        lv_obj_set_style_pad_all(*sl, 8, LV_PART_KNOB);
        lv_obj_set_ext_click_area(*sl, 12);  // the 12 px track is a hard target on a resistive panel
        lv_obj_add_event_cb(*sl, settingsEventThunk, LV_EVENT_VALUE_CHANGED, this);
        lv_obj_add_event_cb(*sl, settingsEventThunk, LV_EVENT_RELEASED, this);
        *valueLabel = text(scr, f20, kSoft, kScreenW - 16 - 62, kRowY[row] + 5, 62, LV_TEXT_ALIGN_RIGHT);
    };
    slider(4, "Max brightness", 10, 100, cfg_.maxBrightness, &sw_.maxSlider, &sw_.maxLabel);
    slider(5, "Min brightness", 0, 100, cfg_.minBrightness, &sw_.minSlider, &sw_.minLabel);

    sw_.recal = button(scr, kRecalX, kRowY[6], kRecalW, kRowH, "Recalibrate touch", f20);
    lv_obj_add_event_cb(sw_.recal, settingsEventThunk, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(sw_.done, settingsEventThunk, LV_EVENT_CLICKED, this);
    // The right-hand end of the recalibrate row is the way to the About screen.
    sw_.about = button(scr, kAboutX, kRowY[6], kAboutW, kRowH, "About", f20);
    lv_obj_add_event_cb(sw_.about, settingsEventThunk, LV_EVENT_CLICKED, this);

    sw_.footer = text(scr, &lv_font_montserrat_14, kDim, 16, kScreenH - 22, kScreenW - 32, LV_TEXT_ALIGN_LEFT, "");
    lv_label_set_long_mode(sw_.footer, LV_LABEL_LONG_DOT);
    lv_obj_set_height(sw_.footer, 18);

    refreshSettingsLabels();
    return scr;
}

lv_obj_t* Ui::buildAboutScreen() {
    using namespace layout;
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(kSettingsBg), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    w_ = Widgets();
    sw_ = SettingsWidgets();

    text(scr, &lv_font_montserrat_24, kWhite, 16, 8, 200, LV_TEXT_ALIGN_LEFT, "About");
    sw_.aboutBack = button(scr, kDoneX, kDoneY, kDoneW, kDoneH, "Back", &lv_font_montserrat_20);
    lv_obj_add_event_cb(sw_.aboutBack, settingsEventThunk, LV_EVENT_CLICKED, this);

    // What the firmware reports about itself: network, memory, card, how long it has run, how fresh the data is.
    std::vector<std::string> lines = hooks_.about ? hooks_.about() : std::vector<std::string>();
    int y = 48;
    for (int i = 0; i < (int)lines.size() && i < kAboutLines; i++, y += 22)
        text(scr, &lv_font_montserrat_16, kSoft, 16, y, kScreenW - 32, LV_TEXT_ALIGN_LEFT, lines[i].c_str());

    // Credits. Open-Meteo's data is CC BY 4.0, which asks for attribution; this is where it is given.
    y = 48 + kAboutLines * 22 + 14;
    box(scr, 16, y - 8, kScreenW - 32, 1, kWhite, LV_OPA_20, 0);
    const char* credits[] = {"Weather data by Open-Meteo.com (CC BY 4.0).",
                             "Warnings from the US National Weather Service.",
                             "Open source, MIT licence. Built with LVGL,",
                             "using Montserrat and Font Awesome Free."};
    for (const char* line : credits) {
        text(scr, &lv_font_montserrat_14, kDim, 16, y, kScreenW - 32, LV_TEXT_ALIGN_LEFT, line);
        y += 18;
    }
    return scr;
}

void Ui::settingsEventThunk(lv_event_t* e) {
    static_cast<Ui*>(lv_event_get_user_data(e))->onSettingsEvent(e);
}

void Ui::onSettingsEvent(lv_event_t* e) {
    lv_obj_t* t = lv_event_get_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    bool commit = false;
    auto step = [](int& hour, int delta) { hour = (hour + delta + 24) % 24; };

    if (t == sw_.units) {
        cfg_.metric = lv_btnmatrix_get_selected_btn(t) == 1;
        commit = true;
    } else if (t == sw_.iconMinus || t == sw_.iconPlus) {
        int n = (int)iconSets_.size();
        if (n >= 2) {
            int d = t == sw_.iconPlus ? 1 : -1;
            int at = -1;
            for (int i = 0; i < n; i++)
                if (iconSets_[i] == cfg_.iconSet) at = i;
            if (at < 0) at = d > 0 ? -1 : 0;  // the current set isn't on the card: start from either end
            cfg_.iconSet = iconSets_[((at + d) % n + n) % n];
            commit = true;
        }
    } else if (t == sw_.sound) {
        cfg_.alertSound = lv_obj_has_state(t, LV_STATE_CHECKED);
        commit = true;
    } else if (t == sw_.clock24) {
        cfg_.clock24 = lv_obj_has_state(t, LV_STATE_CHECKED);
        commit = true;
    } else if (t == sw_.startMinus || t == sw_.startPlus) {
        step(cfg_.nightStartHour, t == sw_.startPlus ? 1 : -1);
        commit = true;
    } else if (t == sw_.endMinus || t == sw_.endPlus) {
        step(cfg_.nightEndHour, t == sw_.endPlus ? 1 : -1);
        commit = true;
    } else if (t == sw_.maxSlider || t == sw_.minSlider) {
        if (code == LV_EVENT_VALUE_CHANGED) {
            int v = lv_slider_get_value(t);
            // The two limits can't cross: dragging one past the other pushes it along.
            if (t == sw_.maxSlider) {
                cfg_.maxBrightness = v;
                if (cfg_.minBrightness > v) {
                    cfg_.minBrightness = v;
                    lv_slider_set_value(sw_.minSlider, v, LV_ANIM_OFF);
                }
            } else {
                cfg_.minBrightness = v;
                if (cfg_.maxBrightness < v) {
                    cfg_.maxBrightness = v;
                    lv_slider_set_value(sw_.maxSlider, v, LV_ANIM_OFF);
                }
            }
            refreshSettingsLabels();
        } else if (code == LV_EVENT_RELEASED) {
            commit = true;  // save once, when the finger lifts, not on every pixel of the drag
        }
    } else if (t == sw_.done) {
        closeSettings();
        return;  // the widgets are gone
    } else if (t == sw_.about) {
        openAbout();
        return;
    } else if (t == sw_.aboutBack) {
        closeAbout();
        return;
    } else if (t == sw_.recal) {
        if (hooks_.recalibrate) hooks_.recalibrate();
        return;
    }

    if (commit) {
        refreshSettingsLabels();
        if (hooks_.changed) hooks_.changed(cfg_);
    }
}

}  // namespace ws
