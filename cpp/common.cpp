#include "common.hpp"
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <ctime>
#include <mutex>

bool g_debugLog = false;

std::string format(const char *fmt, ...) {
    va_list a, b;
    va_start(a, fmt);
    va_copy(b, a);
    int n = vsnprintf(nullptr, 0, fmt, a);
    std::string s(n > 0 ? n : 0, 0);
    if (n > 0) vsnprintf(&s[0], n + 1, fmt, b);
    va_end(a);
    va_end(b);
    return s;
}

// ---- time
uint64_t tickMs() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static LocalTime fromTm(const tm &t) {
    return {t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec};
}

LocalTime localNow() {
    time_t now = time(nullptr);
    tm t = {};
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    return fromTm(t);
}

LocalTime utcNow() {
    time_t now = time(nullptr);
    tm t = {};
#ifdef _WIN32
    gmtime_s(&t, &now);
#else
    gmtime_r(&now, &t);
#endif
    return fromTm(t);
}

bool utcToLocal(LocalTime &u) {
    tm t = {};
    t.tm_year = u.year - 1900; t.tm_mon = u.month - 1; t.tm_mday = u.day;
    t.tm_hour = u.hour; t.tm_min = u.minute; t.tm_sec = u.second;
#ifdef _WIN32
    time_t when = _mkgmtime(&t);
    if (when == (time_t)-1 || localtime_s(&t, &when)) return false;
#else
    time_t when = timegm(&t);
    if (when == (time_t)-1 || !localtime_r(&when, &t)) return false;
#endif
    u = fromTm(t);
    return true;
}

int weekdayOf(int y, int m, int d) {   // 0 = Sunday (Sakamoto's method)
    static const int shift[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 1 || m > 12) return 0;
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + shift[m - 1] + d) % 7;
}

// ---- logging
static std::mutex logMutex;
static void logLine(const char *level, const std::string &msg) {
    std::lock_guard<std::mutex> lock(logMutex);
    const LocalTime t = localNow();
    appendLog(format("%04d-%02d-%02d %02d:%02d:%02d %s weather: %s", t.year, t.month, t.day, t.hour, t.minute,
                     t.second, level, msg.c_str()));
}

void logInfo(const std::string &msg) { logLine("INFO", msg); }
void logWarn(const std::string &msg) { logLine("WARNING", msg); }
void logDebug(const std::string &msg) { if (g_debugLog) logLine("DEBUG", msg); }

// ---- HTTP helpers
std::string urlEncode(const std::string &s) {
    std::string o;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
        else o += format("%%%02X", c);
    }
    return o;
}

// ---- config
const std::vector<Option> &providers() {
    static const std::vector<Option> p = {{"bbc", "BBC Weather"}, {"met", "Met Office"}, {"open", "Open-Meteo"}};
    return p;
}

const std::vector<std::pair<int, std::string>> &cycleOptions() {
    static const std::vector<std::pair<int, std::string>> c = {
        {1, "1s"}, {5, "5s"}, {10, "10s"}, {60, "1m"}, {600, "10m"}, {1800, "30m"}, {3600, "1hr"}};
    return c;
}

std::string providerLabel(const std::string &key) {
    for (const auto &p : providers())
        if (p.value == key) return p.label;
    return key;
}

std::string cycleLabel(int secs) {
    for (const auto &c : cycleOptions())
        if (c.first == secs) return c.second;
    return format("%ds", secs);
}

// name, GeoNames id (BBC Weather uses these), latitude / longitude
static const std::vector<Location> &defaultLocations() {
    static const std::vector<Location> d = {
        {"London", 2643743, 51.5074, -0.1278},     {"Birmingham", 2655603, 52.4862, -1.8904},
        {"Manchester", 2643123, 53.4808, -2.2426}, {"Leeds", 2644688, 53.8008, -1.5491},
        {"Newcastle", 2641673, 54.9783, -1.6178},  {"Bristol", 2654675, 51.4545, -2.5879},
        {"Cardiff", 2653822, 51.4816, -3.1791},    {"Edinburgh", 2650225, 55.9533, -3.1883},
        {"Glasgow", 2648579, 55.8642, -4.2518},    {"Belfast", 2655984, 54.5973, -5.9301}};
    return d;
}

const Location &Config::find(const std::string &name) const {
    for (const auto &l : locations)
        if (l.name == name) return l;
    return locations.front();
}

bool Config::isActive(const std::string &name) const {
    return std::find(active.begin(), active.end(), name) != active.end();
}

Config loadConfig() {
    Config c;
    std::string text;
    Json doc;
    if (readFile(configPath(), text) && Json::parse(text, doc) && doc.type == Json::Obj) c.raw = doc;
    const Json &j = c.raw;
    c.provider = j["provider"].str(c.provider);
    c.location = j["location"].str(c.location);
    c.units = j["units"].str(c.units) == "F" ? "F" : "C";
    c.openMeteoModel = j["open_meteo_model"].str(c.openMeteoModel);
    c.metKey = j["met_office_api_key"].str();
    c.cycleSecs = j["cycle_secs"].integer().value_or(10);
    for (const auto &l : j["locations"].items) {
        Location loc;
        loc.name = l["name"].str();
        loc.geonames = (long long)l["geonames"].num().value_or(0);
        loc.lat = l["lat"].num().value_or(0);
        loc.lon = l["lon"].num().value_or(0);
        if (!loc.name.empty()) c.locations.push_back(loc);
    }
    if (c.locations.empty()) c.locations = defaultLocations();

    auto known = [&](const std::string &n) {
        for (const auto &l : c.locations)
            if (l.name == n) return true;
        return false;
    };
    c.active.clear();
    for (const auto &n : j["active_locations"].items)
        if (known(n.str()) && !c.isActive(n.str())) c.active.push_back(n.str());
    if (c.active.empty())   // older configs only had "location"
        c.active.push_back(known(c.location) ? c.location : c.locations.front().name);
    if (!c.isActive(c.location)) c.location = c.active.front();
    bool valid = false;
    for (const auto &o : cycleOptions()) valid = valid || o.first == c.cycleSecs;
    if (!valid) c.cycleSecs = 10;
    return c;
}

void saveConfig(Config &c) {
    Json active = Json::array(), locations = Json::array();
    for (const auto &n : c.active) active.push(n);
    for (const auto &l : c.locations) {
        Json o = Json::object();
        o.set("name", l.name);
        o.set("geonames", l.geonames);
        o.set("lat", l.lat);
        o.set("lon", l.lon);
        locations.push(o);
    }
    c.raw.set("provider", c.provider);
    c.raw.set("location", c.location);
    c.raw.set("active_locations", active);
    c.raw.set("cycle_secs", c.cycleSecs);
    c.raw.set("units", c.units);
    c.raw.set("open_meteo_model", c.openMeteoModel);
    c.raw.set("met_office_api_key", c.metKey);
    c.raw.set("locations", locations);
    if (!writeFile(configPath(), c.raw.dump())) logWarn("saving config failed");
}
