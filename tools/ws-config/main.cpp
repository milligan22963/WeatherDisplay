// ws-config: create or check the weather.json that goes on the display's SD card.
//
//   ws-config                          prompt for everything, write ./weather.json
//   ws-config --out /media/me/SD       write /media/me/SD/weather.json
//   ws-config --check weather.json     validate an existing file
//
// Any setting can also be given as a flag; prompts are skipped for settings
// that were. Validation is the firmware's own (core/src/config.cpp).

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "ws/config.h"
#include "ws/geocode.h"

namespace {

void usage() {
    std::puts(
        "usage: ws-config [--out PATH] [--check FILE] [options]\n"
        "\n"
        "  --out PATH          file, or directory to put weather.json in (default ./weather.json)\n"
        "  --check FILE        validate FILE and exit\n"
        "\n"
        "  --ssid S            WiFi network name\n"
        "  --password P        WiFi password (visible in `ps`; the prompt is safer)\n"
        "  --lat N --lon N     location\n"
        "  --place NAME        label shown on screen (optional)\n"
        "  --also NAME,LAT,LON another place to switch to by tapping the name (repeatable, up to 6)\n"
        "  --metric | --imperial  Celsius and km/h, or Fahrenheit and mph\n"
        "  --nws-alerts        show National Weather Service warnings and watches (US only)\n"
        "  --contact STR       website or email sent to the NWS to identify this device\n"
        "  --alert-sound       beep for a new warning (speaker on JP1)\n"
        "  --icon-set NAME     icon style, a folder under icons/ on the card (default classic)\n"
        "  --rotate180         flip the landscape orientation (USB port on the other side)\n"
        "  --refresh MIN      minutes between forecast updates (default 15)\n"
        "  --storm-refresh MIN minutes between updates while thunder is forecast (default 5)\n"
        "  --night START-END   screen-off hours, e.g. 22-6 (default 22-6)\n"
        "  --brightness MIN-MAX  percent range for ambient dimming (default 15-100)\n"
        "  --presence MM       ToF distance counted as 'someone is here' (default 1000)");
}

std::string readFile(const std::string& path, bool& ok) {
    std::ifstream f(path, std::ios::binary);
    ok = f.good();
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Prompts with a default; empty input keeps the default.
std::string ask(const std::string& label, const std::string& def, bool hidden = false) {
    std::cout << label;
    if (!def.empty() && !hidden) std::cout << " [" << def << "]";
    std::cout << ": " << std::flush;

    termios old{};
    bool restore = hidden && isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &old) == 0;
    if (restore) {
        termios t = old;
        t.c_lflag &= ~ECHO;
        tcsetattr(STDIN_FILENO, TCSANOW, &t);
    }
    std::string line;
    bool got = static_cast<bool>(std::getline(std::cin, line));
    if (restore) {
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
        std::cout << "\n";
    }
    if (!got) {
        std::cerr << "\nno input; use flags for non-interactive use (--help)\n";
        std::exit(2);
    }
    return line.empty() ? def : line;
}

bool parseRange(const std::string& s, int& a, int& b) {
    return std::sscanf(s.c_str(), "%d-%d", &a, &b) == 2;
}

// Each settings prompt loops until the value is usable, so a typo costs one
// line instead of the whole session. The final validateConfig is the backstop.
double askNumber(const std::string& label, double lo, double hi) {
    for (;;) {
        std::string s = ask(label, "");
        char* end = nullptr;
        double v = std::strtod(s.c_str(), &end);
        if (!s.empty() && *end == '\0' && v >= lo && v <= hi) return v;
        std::cerr << "  enter a number from " << lo << " to " << hi << "\n";
    }
}

// ── Finding the location ───────────────────────────────────────────────────────────────────

bool yes(const std::string& answer) {
    return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
}

// Fetches a URL with curl, run directly rather than through a shell: the URL contains text the
// user typed. Fails with a reason for the user, not a crash, if there's no curl or no network.
bool fetch(const std::string& url, std::string& body, std::string& err) {
    int fds[2];
    if (pipe(fds) != 0) {
        err = "could not start curl";
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        err = "could not start curl";
        return false;
    }
    if (pid == 0) {
        dup2(fds[1], STDOUT_FILENO);
        close(fds[0]);
        close(fds[1]);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) dup2(null, STDERR_FILENO);
        execlp("curl", "curl", "-fsS", "--max-time", "10", "-A", "ws-config", "--", url.c_str(), (char*)nullptr);
        _exit(127);
    }
    close(fds[1]);
    body.clear();
    char buf[4096];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof(buf))) > 0) body.append(buf, (size_t)n);
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
        err = "curl is not installed (try: sudo apt install curl)";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err = "could not reach the service; is the internet up?";
        return false;
    }
    return true;
}

void setLocation(ws::Config& c, const ws::Place& p) {
    c.lat = p.lat;
    c.lon = p.lon;
    if (c.place.empty()) c.place = p.name;  // becomes the default for the label question
    std::printf("  -> %.4f, %.4f\n", p.lat, p.lon);
}

bool searchPlace(ws::Config& c) {
    std::string query = ask("Town name or ZIP code (the town alone, like New York, not New York, NY)", "");
    if (query.empty()) return false;
    std::string body, err;
    std::vector<ws::Place> found;
    if (!fetch(ws::geocodeUrl(query), body, err) || !ws::parseGeocode(body.data(), body.size(), found, err)) {
        std::cerr << "  " << err << "\n";
        return false;
    }
    if (found.empty()) {
        std::cerr << "  no match; try just the town name, or a ZIP code\n";
        return false;
    }
    std::cout << "\n";
    for (size_t i = 0; i < found.size(); i++)
        std::printf("  [%zu] %s   (%.3f, %.3f)\n", i + 1, ws::describePlace(found[i]).c_str(), found[i].lat, found[i].lon);
    for (;;) {
        std::string pick = ask("Number of your place (0 to go back)", found.size() == 1 ? "1" : "");
        if (pick == "0") return false;
        size_t i = pick.empty() ? 0 : (size_t)std::atoi(pick.c_str());
        if (i >= 1 && i <= found.size()) {
            setLocation(c, found[i - 1]);
            return true;
        }
        std::cerr << "  enter a number from the list\n";
    }
}

// An IP address says where the provider's network is, not where you are, so this is a starting
// point to confirm, never applied silently, and it names who will see the address.
bool guessPlace(ws::Config& c) {
    std::cout << "\n  This asks ipwho.is (or ipinfo.io if that fails) where your internet connection appears\n"
                 "  to be. Whichever answers will see your public IP address. The answer is only\n"
                 "  approximate: your provider's network can be in a different town from you.\n";
    if (!yes(ask("Continue? (y/n)", "n"))) return false;
    ws::Place guess;
    std::string err;
    bool got = false;
    for (const char* url : ws::kIpLookupUrls) {
        std::string body;
        if (fetch(url, body, err) && ws::parseIpLocation(body.data(), body.size(), guess, err)) {
            got = true;
            break;
        }
    }
    if (!got) {
        std::cerr << "  " << err << "\n";
        return false;
    }
    std::printf("  Your connection appears to be near: %s   (%.3f, %.3f)\n", ws::describePlace(guess).c_str(), guess.lat,
                guess.lon);
    if (!yes(ask("Use this location? (y/n; n lets you search for your town instead)", "y"))) return false;
    setLocation(c, guess);
    return true;
}

// Returns true once c has a location; false means "ask for the numbers".
bool findLocation(ws::Config& c) {
    for (;;) {
        std::cout << "\nHow should we find your location?\n"
                     "  [1] Search by town name or ZIP code (asks Open-Meteo, who also supply the forecasts)\n"
                     "  [2] Guess from my internet connection (approximate; you confirm it)\n"
                     "  [3] I'll type the latitude and longitude\n";
        std::string choice = ask("Choice", "1");
        if (choice == "3") return false;
        if (choice == "1") {
            if (searchPlace(c)) return true;
        } else if (choice == "2") {
            if (guessPlace(c)) return true;
        } else {
            std::cerr << "  enter 1, 2 or 3\n";
        }
    }
}

// "Tokyo,35.68,139.69" -> a Location. The name may itself contain commas; the numbers are the last two.
bool parseAlso(const std::string& arg, ws::Location& out) {
    size_t b = arg.rfind(','), a = b == std::string::npos || b == 0 ? std::string::npos : arg.rfind(',', b - 1);
    if (a == std::string::npos || a == 0) return false;
    char* end = nullptr;
    std::string latText = arg.substr(a + 1, b - a - 1), lonText = arg.substr(b + 1);
    out.lat = std::strtod(latText.c_str(), &end);
    if (latText.empty() || *end) return false;
    out.lon = std::strtod(lonText.c_str(), &end);
    if (lonText.empty() || *end) return false;
    out.name = arg.substr(0, a);
    return true;
}

// At a terminal: offer more places, found the same way as the first. Tapping the place name on the
// device cycles through them; home stays first and the screen returns to it after a few minutes.
void addMorePlaces(ws::Config& c) {
    std::printf("\nThe place name on the screen can be tapped to look at other places for a few minutes.\n");
    while (c.moreLocations.size() < ws::kMaxMoreLocations &&
           yes(ask(c.moreLocations.empty() ? "Add another place to switch to? (y/n)" : "Add one more? (y/n)", "n"))) {
        ws::Config tmp;
        if (!findLocation(tmp)) {
            tmp.lat = askNumber("Latitude  (e.g. 35.68)", -90, 90);
            tmp.lon = askNumber("Longitude (e.g. 139.69)", -180, 180);
        }
        ws::Location l;
        l.lat = tmp.lat;
        l.lon = tmp.lon;
        l.name = ask("Name shown on screen", tmp.place);
        if (l.name.empty()) {
            std::cerr << "  it needs a name; not added\n";
            continue;
        }
        c.moreLocations.push_back(l);
    }
}

// The prompt is hidden, so a typo can't be seen: ask twice and compare. A mistyped password
// otherwise looks exactly like a network problem on the device (disconnect reason 202).
// Scripted (non-terminal) input has nothing to confirm against, so it is read once.
std::string askPassword() {
    for (;;) {
        std::string first = ask("WiFi password (empty for an open network)", "", true);
        if (!isatty(STDIN_FILENO)) return first;
        std::string again = ask("Type it again to confirm", "", true);
        if (first == again) return first;
        std::cerr << "  they didn't match, try again\n";
    }
}

int check(const std::string& path) {
    bool ok;
    std::string text = readFile(path, ok);
    if (!ok) {
        std::cerr << "cannot read " << path << "\n";
        return 1;
    }
    ws::Config c;
    std::string err;
    if (!ws::parseConfig(text.data(), text.size(), c, err)) {
        std::cerr << path << ": " << err << "\n";
        return 1;
    }
    std::printf("%s: ok (ssid \"%s\", %.4f,%.4f, %s)\n", path.c_str(), c.ssid.c_str(), c.lat, c.lon,
                c.metric ? "metric" : "imperial");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    ws::Config c;
    std::string out = ws::kConfigFileName;
    bool haveSsid = false, havePassword = false, haveLat = false, haveLon = false, havePlace = false;
    bool haveUnits = false, haveNws = false, haveContact = false, haveAlso = false;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::cerr << a << " needs a value\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--help" || a == "-h") { usage(); return 0; }
        else if (a == "--check") return check(next());
        else if (a == "--out") out = next();
        else if (a == "--ssid") { c.ssid = next(); haveSsid = true; }
        else if (a == "--password") { c.password = next(); havePassword = true; }
        else if (a == "--lat") { c.lat = std::atof(next().c_str()); haveLat = true; }
        else if (a == "--lon") { c.lon = std::atof(next().c_str()); haveLon = true; }
        else if (a == "--place") { c.place = next(); havePlace = true; }
        else if (a == "--also") {
            ws::Location l;
            if (!parseAlso(next(), l)) { std::cerr << "--also wants NAME,LAT,LON\n"; return 2; }
            c.moreLocations.push_back(l);
            haveAlso = true;
        }
        else if (a == "--metric") { c.metric = true; haveUnits = true; }
        else if (a == "--imperial") { c.metric = false; haveUnits = true; }
        else if (a == "--icon-set") c.iconSet = next();
        else if (a == "--nws-alerts") { c.nwsAlerts = true; haveNws = true; }
        else if (a == "--no-nws-alerts") { c.nwsAlerts = false; haveNws = true; }
        else if (a == "--contact") { c.nwsContact = next(); haveContact = true; }
        else if (a == "--alert-sound") c.alertSound = true;
        else if (a == "--rotate180") c.rotate180 = true;
        else if (a == "--refresh") c.refreshMinutes = std::atoi(next().c_str());
        else if (a == "--storm-refresh") c.stormRefreshMinutes = std::atoi(next().c_str());
        else if (a == "--night") {
            if (!parseRange(next(), c.nightStartHour, c.nightEndHour)) { std::cerr << "--night wants START-END\n"; return 2; }
        } else if (a == "--brightness") {
            if (!parseRange(next(), c.minBrightness, c.maxBrightness)) { std::cerr << "--brightness wants MIN-MAX\n"; return 2; }
        } else if (a == "--presence") c.presenceMm = std::atoi(next().c_str());
        else { std::cerr << "unknown option " << a << "\n"; usage(); return 2; }
    }

    if (!haveSsid) c.ssid = ask("WiFi network name (SSID)", "");
    if (!havePassword) c.password = askPassword();
    // The lookup menu is for people at a terminal; scripts that pipe answers in keep the old prompts.
    if (!haveLat && !haveLon && isatty(STDIN_FILENO) && findLocation(c)) haveLat = haveLon = true;
    if (!haveLat) c.lat = askNumber("Latitude  (e.g. 40.71)", -90, 90);
    if (!haveLon) c.lon = askNumber("Longitude (e.g. -74.01)", -180, 180);
    if (!havePlace) c.place = ask("Place name shown on screen (optional)", c.place);
    if (!haveAlso && isatty(STDIN_FILENO)) addMorePlaces(c);
    if (!haveUnits) c.metric = ask("Units: imperial or metric", "imperial") == "metric";
    if (!haveNws) {
        std::string a = ask("Show National Weather Service warnings? US only (y/n)", "n");
        c.nwsAlerts = !a.empty() && (a[0] == 'y' || a[0] == 'Y');
    }
    if (c.nwsAlerts && !haveContact)
        c.nwsContact = ask("Contact the NWS can reach, e.g. a website or email (optional)", "");

    std::string err;
    if (!ws::validateConfig(c, err)) {
        std::cerr << "invalid settings: " << err << "\n";
        return 1;
    }

    struct stat st {};
    if (stat(out.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        if (out.back() != '/') out += '/';
        out += ws::kConfigFileName;
    }

    // Create with owner-only access: the file holds a WiFi password. FAT-formatted
    // SD cards ignore the mode, which is fine; this protects copies left on the laptop.
    int fd = ::open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        std::perror(out.c_str());
        return 1;
    }
    std::string text = ws::serializeConfig(c);
    ssize_t n = ::write(fd, text.data(), text.size());
    ::close(fd);
    if (n != static_cast<ssize_t>(text.size())) {
        std::perror(out.c_str());
        return 1;
    }

    std::printf("wrote %s\n", out.c_str());
    std::printf("Copy it to the root of the FAT32-formatted SD card as %s.\n", ws::kConfigFileName);
    return 0;
}
