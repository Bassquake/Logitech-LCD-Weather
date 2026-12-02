#include "places.hpp"
#include <stdexcept>

std::vector<Found> searchPlaces(const std::string &text) {
    HttpResponse r = httpsGet("https://geocoding-api.open-meteo.com/v1/search?name=" + urlEncode(text) +
                              "&count=10&language=en&format=json");
    Json doc;
    if (!r.ok() || !Json::parse(r.body, doc))
        throw std::runtime_error(r.error.empty() ? "unreadable response" : r.error);
    std::vector<Found> found;
    for (const auto &p : doc["results"].items) {
        Found f;
        f.name = p["name"].str();
        f.region = p["admin1"].str(p["country_code"].str());
        f.id = (long long)p["id"].num().value_or(0);
        f.lat = p["latitude"].num().value_or(0);
        f.lon = p["longitude"].num().value_or(0);
        f.label = f.name;
        for (const char *k : {"admin1", "country"}) {
            std::string part = p[k].str();
            if (!part.empty()) f.label += ", " + part;
        }
        if (!f.name.empty()) found.push_back(f);
    }
    return found;
}

std::string addPlace(Config &cfg, const Found &f) {
    auto taken = [&](const std::string &n) {
        for (const auto &l : cfg.locations)
            if (l.name == n) return true;
        return false;
    };
    std::string name;
    for (const auto &l : cfg.locations)
        if (l.geonames == f.id) name = l.name;   // already saved: reuse it
    if (name.empty()) {
        name = f.name;
        if (taken(name)) name = f.name + " (" + f.region + ")";
        const std::string base = name;
        for (int k = 2; taken(name); k++) name = base + " " + std::to_string(k);
        cfg.locations.push_back({name, f.id, f.lat, f.lon});
    }
    if (!cfg.isActive(name)) cfg.active.push_back(name);
    return name;
}
