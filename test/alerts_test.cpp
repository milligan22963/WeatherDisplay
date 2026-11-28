#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "ws/alerts.h"

using namespace ws;

static std::string fixture(const char* name) {
    std::ifstream f(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static Alert alert(const char* event, Severity s = Severity::Severe) {
    Alert a;
    a.event = event;
    a.severity = s;
    return a;
}

int main() {
    std::string err;
    std::vector<Alert> alerts;

    // A real response for a point with nothing active.
    std::string none = fixture("alerts_none.json");
    CHECK(parseAlerts(none.data(), none.size(), alerts, err));
    CHECK(alerts.empty());
    CHECK(!pickBanner(alerts).active);

    // Two real features (a Flood Warning with a polygon, a Rip Current Statement), each 7-12 KB.
    // Only the event and severity survive the filter. Read both from a buffer and from a
    // std::ifstream, the stand-in for the firmware's HTTP stream.
    std::string mixed = fixture("alerts_mixed.json");
    CHECK(mixed.size() > 15000);
    CHECK(parseAlerts(mixed.data(), mixed.size(), alerts, err));
    CHECK(alerts.size() == 2);
    CHECK(alerts[0].event == "Flood Warning" && alerts[0].severity == Severity::Severe);
    CHECK(alerts[1].event == "Rip Current Statement" && alerts[1].severity == Severity::Moderate);
    CHECK(!pickBanner(alerts).active);  // neither is worth a banner

    {
        std::ifstream stream(std::string(FIXTURE_DIR) + "/alerts_mixed.json", std::ios::binary);
        std::vector<Alert> viaStream;
        CHECK(parseAlertsFrom(stream, viaStream, err));
        CHECK(viaStream.size() == 2 && viaStream[0].event == "Flood Warning");
    }

    // The same real data with the first event renamed: a storm warning gets through.
    {
        std::string edited = mixed;
        size_t at = edited.find("\"event\": \"Flood Warning\"");
        CHECK(at != std::string::npos);
        edited.replace(at, std::string("\"event\": \"Flood Warning\"").size(), "\"event\": \"Severe Thunderstorm Warning\"");
        CHECK(parseAlerts(edited.data(), edited.size(), alerts, err));
        AlertBanner b = pickBanner(alerts);
        CHECK(b.active && b.warning && b.text == "SEVERE THUNDERSTORM WARNING");
    }

    // The API reports problems (e.g. a point outside the US) as a small error object.
    const char* bad = R"({"title":"Unprocessable Entity","status":404,"detail":"Unable to provide data for requested point 1.0000,1.0000"})";
    CHECK(!parseAlerts(bad, std::string(bad).size(), alerts, err) && err.find("Unable to provide") != std::string::npos);
    CHECK(!parseAlerts("not json", 8, alerts, err));

    // Which alert wins, and how it reads.
    {
        std::vector<Alert> v = {alert("Severe Thunderstorm Watch"), alert("Tornado Warning", Severity::Extreme)};
        AlertBanner b = pickBanner(v);
        CHECK(b.active && b.warning && b.text == "TORNADO WARNING +1");

        v = {alert("Severe Thunderstorm Watch")};
        b = pickBanner(v);
        CHECK(b.active && !b.warning && b.text == "SEVERE THUNDERSTORM WATCH");

        v = {alert("Tornado Watch"), alert("Severe Thunderstorm Warning")};
        CHECK(pickBanner(v).text == "SEVERE THUNDERSTORM WARNING +1");

        v = {alert("Flash Flood Warning")};
        CHECK(pickBanner(v).active && pickBanner(v).warning);

        v = {alert("Tsunami Warning", Severity::Extreme)};  // anything rated Extreme
        CHECK(pickBanner(v).active && pickBanner(v).warning);

        v = {alert("Flood Warning"), alert("Wind Advisory", Severity::Minor), alert("Special Weather Statement", Severity::Moderate)};
        CHECK(!pickBanner(v).active);  // river floods last days; advisories aren't worth a banner

        // Winter: ice storm and blizzard rank above a plain winter storm warning; the watch is amber.
        v = {alert("Winter Storm Warning"), alert("Ice Storm Warning")};
        b = pickBanner(v);
        CHECK(b.active && b.warning && b.text == "ICE STORM WARNING +1");
        v = {alert("Winter Storm Warning")};
        CHECK(pickBanner(v).active && pickBanner(v).warning && pickBanner(v).text == "WINTER STORM WARNING");
        v = {alert("Blizzard Warning", Severity::Severe)};
        CHECK(pickBanner(v).text == "BLIZZARD WARNING");
        v = {alert("Winter Storm Watch")};
        b = pickBanner(v);
        CHECK(b.active && !b.warning && b.text == "WINTER STORM WATCH");
        v = {alert("Winter Weather Advisory", Severity::Minor), alert("Freezing Rain Advisory", Severity::Minor),
             alert("Wind Chill Advisory", Severity::Minor)};
        CHECK(!pickBanner(v).active);  // advisories are too frequent to interrupt for
        v = {alert("Severe Thunderstorm Warning"), alert("Winter Storm Warning")};
        CHECK(pickBanner(v).text == "SEVERE THUNDERSTORM WARNING +1");  // a tornado/storm outranks winter
        v = {alert("Ice Storm Warning"), alert("Tornado Warning")};
        CHECK(pickBanner(v).text == "TORNADO WARNING +1");

        // Flood Watch: amber, the lowest watch, and it still loses to everything else; the NWS rates it Severe, not Extreme.
        v = {alert("Flood Watch", Severity::Severe)};
        b = pickBanner(v);
        CHECK(b.active && !b.warning && b.text == "FLOOD WATCH");
        v = {alert("Flood Watch", Severity::Severe), alert("Wind Advisory", Severity::Moderate)};
        CHECK(pickBanner(v).text == "FLOOD WATCH");  // the ignored advisory neither shows nor adds to the count
        v = {alert("Flood Watch", Severity::Severe), alert("Winter Storm Watch")};
        CHECK(pickBanner(v).text == "WINTER STORM WATCH +1");
        v = {alert("Flood Watch", Severity::Severe), alert("Severe Thunderstorm Watch")};
        CHECK(pickBanner(v).text == "SEVERE THUNDERSTORM WATCH +1");
        v = {alert("Flood Watch", Severity::Severe), alert("Flash Flood Warning")};
        b = pickBanner(v);
        CHECK(b.warning && b.text == "FLASH FLOOD WARNING +1");  // an actual flash flood outranks the watch
        v = {alert("Flood Advisory", Severity::Minor), alert("Coastal Flood Warning", Severity::Severe),
             alert("Flood Warning", Severity::Moderate)};
        CHECK(!pickBanner(v).active);  // still ignored: river and coastal alerts run for days

        CHECK(!pickBanner({}).active);
    }
    CHECK(alertPriority(alert("Winter Storm Watch")) > alertPriority(alert("Flood Watch")));
    CHECK(alertPriority(alert("Flood Watch")) > 0);
    CHECK(alertPriority(alert("Tornado Warning")) > alertPriority(alert("Severe Thunderstorm Warning")));
    CHECK(alertPriority(alert("Severe Thunderstorm Warning")) > alertPriority(alert("Tornado Watch")));

    CHECK(alertRefreshMinutes(false, false) == 5);
    CHECK(alertRefreshMinutes(true, false) == 2);
    CHECK(alertRefreshMinutes(false, true) == 2);

    // Request building. The contact string comes from the config, never the source.
    Config c;
    c.lat = 40.71;
    c.lon = -74.01;
    CHECK(buildAlertsQuery(c) == "/alerts/active?point=40.7100,-74.0100&status=actual");
    CHECK(alertsUserAgent(c) == "WeatherScreen");
    c.nwsContact = "afmsoftware.com";
    CHECK(alertsUserAgent(c) == "WeatherScreen (afmsoftware.com)");

    return checkFailures();
}
