#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "ws/geocode.h"

using namespace ws;

static std::string fixture(const char* name) {
    std::ifstream f(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static bool geo(const std::string& json, std::vector<Place>& out, std::string& err) {
    return parseGeocode(json.data(), json.size(), out, err);
}

static bool ip(const std::string& json, Place& out, std::string& err) {
    return parseIpLocation(json.data(), json.size(), out, err);
}

int main() {
    std::string err;

    // Place search: a real response from Open-Meteo's geocoding service for an ambiguous name.
    std::vector<Place> places;
    CHECK(geo(fixture("geocode_springfield.json"), places, err));
    CHECK(places.size() == 5);
    const Place* il = nullptr;
    const Place* mo = nullptr;
    for (const Place& p : places) {
        if (p.region == "Illinois") il = &p;
        if (p.region == "Missouri") mo = &p;
    }
    CHECK(il != nullptr && mo != nullptr);
    if (il) {
        CHECK(il->name == "Springfield" && il->country == "US" && il->county == "Sangamon");
        CHECK_NEAR(il->lat, 39.802, 1e-3);
        CHECK_NEAR(il->lon, -89.644, 1e-3);
        CHECK(describePlace(*il) == "Springfield (Sangamon), Illinois, US");  // the county tells the Springfields apart
    }
    if (mo) CHECK(describePlace(*mo) == "Springfield (Greene), Missouri, US");

    // The county is left out when it only repeats the town's name, or is missing.
    Place same;
    same.name = "Orange";
    same.county = "Orange";
    same.region = "California";
    same.country = "US";
    CHECK(describePlace(same) == "Orange, California, US");
    Place noCounty;
    noCounty.name = "New York";
    noCounty.region = "New York";
    noCounty.country = "US";
    CHECK(describePlace(noCounty) == "New York, New York, US");

    CHECK(geo(fixture("geocode_none.json"), places, err));  // no match is not an error
    CHECK(places.empty());
    CHECK(!geo(R"({"error":true,"reason":"Parameter count must be between 1 and 100"})", places, err) &&
          err.find("Parameter count") != std::string::npos);
    CHECK(!geo("not json", places, err));
    // Results missing coordinates, or out of range, are dropped rather than trusted.
    CHECK(geo(R"({"results":[{"name":"A","latitude":95,"longitude":0},{"name":"B"},{"name":"C","latitude":1,"longitude":2}]})", places, err));
    CHECK(places.size() == 1 && places[0].name == "C");

    // IP lookups: both services' real replies for 8.8.8.8, and their error shapes.
    Place p;
    CHECK(ip(fixture("ip_ipwho.json"), p, err));
    CHECK(p.name == "San Jose" && p.region == "California" && p.country == "US");
    CHECK_NEAR(p.lat, 37.339, 1e-2);
    CHECK_NEAR(p.lon, -121.895, 1e-2);
    CHECK(ip(fixture("ip_ipinfo.json"), p, err));
    CHECK(p.name == "Mountain View" && p.country == "US");
    CHECK_NEAR(p.lat, 37.4056, 1e-3);
    CHECK_NEAR(p.lon, -122.0775, 1e-3);
    CHECK(!ip(fixture("ip_ipwho_error.json"), p, err) && err.find("404") != std::string::npos);
    CHECK(!ip(R"({"city":"Nowhere"})", p, err));
    CHECK(!ip(R"({"loc":"999,0","city":"x"})", p, err));
    CHECK(!ip(R"({"loc":"garbage"})", p, err));
    CHECK(!ip("not json", p, err));

    // Building the request: user-typed text must not be able to alter the URL.
    CHECK(percentEncode("New York, NY") == "New%20York%2C%20NY");
    CHECK(percentEncode("S\xC3\xA3o Paulo") == "S%C3%A3o%20Paulo");
    CHECK(percentEncode("a&count=100#x") == "a%26count%3D100%23x");
    CHECK(percentEncode("23093") == "23093");
    std::string url = geocodeUrl("Springfield & friends");
    CHECK(url == "https://geocoding-api.open-meteo.com/v1/search?name=Springfield%20%26%20friends&count=5&language=en&format=json");

    return checkFailures();
}
