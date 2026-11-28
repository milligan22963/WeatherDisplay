#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace ws {

// Finding the user's latitude and longitude, for ws-config on a laptop (the device never does
// this). Two routes: look a place name or ZIP code up in Open-Meteo's geocoding service, the same
// provider as the forecasts, or guess from the internet connection's address. The guess is only
// approximate and needs the user's consent: it shows their public IP address to a third party.

struct Place {
    std::string name;     // "Springfield"
    std::string county;   // "Sangamon" (tells apart towns of the same name in one state)
    std::string region;   // "Illinois"
    std::string country;  // "US"
    double lat = 0;
    double lon = 0;
};

// "New York, New York, US", or "Springfield (Sangamon), Illinois, US" when the county adds information.
std::string describePlace(const Place& p);

// Percent-encodes UTF-8 text for a URL query, leaving only unreserved characters as they are.
std::string percentEncode(const std::string& s);

// Full https URL for a place-name or postal-code search.
std::string geocodeUrl(const std::string& query, int count = 5);

// No match is not an error: out is empty. An API error body or bad JSON is.
bool parseGeocode(const char* json, size_t len, std::vector<Place>& out, std::string& err);

// Tried in order until one answers.
constexpr const char* kIpLookupUrls[] = {"https://ipwho.is/", "https://ipinfo.io/json"};

// Understands both services' replies (ipwho.is: latitude/longitude; ipinfo.io: "loc":"lat,lon").
bool parseIpLocation(const char* json, size_t len, Place& out, std::string& err);

}  // namespace ws
