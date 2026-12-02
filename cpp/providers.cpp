#include "providers.hpp"
#include <algorithm>
#include <cmath>

namespace {

const char *const COMPASS[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                               "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};

std::string compass(const Json &deg) {
    auto d = deg.num();
    if (!d) return "";
    return COMPASS[(int)(std::fmod(std::fmod(*d, 360.0) + 360.0, 360.0) / 22.5 + .5) % 16];
}

std::string localStamp(const char *pattern) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return format(pattern, t.wYear, t.wMonth, t.wDay, t.wHour);
}

Json getJson(const std::string &url, const std::vector<std::string> &headers = {}, bool secret = false) {
    HttpResponse r = httpsGet(url, headers, secret);
    if (!r.ok()) throw std::runtime_error(r.error);
    Json j;
    if (!Json::parse(r.body, j)) throw std::runtime_error("unreadable response");
    return j;
}

// ================= BBC Weather (unofficial JSON endpoints behind bbc.co.uk/weather)
const char *const BBC = "https://weather-broker-cdn.api.bbci.co.uk/en/";

Weather fetchBbc(long long id, const std::string &units) {
    Json forecast = getJson(format("%sforecast/aggregated/%lld", BBC, id));
    Json observation;
    try { observation = getJson(format("%sobservation/%lld", BBC, id)); }
    catch (const std::exception &) {}
    return parseBbc(forecast, observation, units);
}

// ================= Open-Meteo (keyless); WMO weather codes mapped to BBC codes
struct Wmo { int code; const char *text; int day, night; };
const Wmo WMO[] = {
    {0, "Clear sky", 1, 0},       {1, "Mainly clear", 3, 2},     {2, "Partly cloudy", 3, 2},
    {3, "Overcast", 8, 8},        {45, "Fog", 6, 6},             {48, "Freezing fog", 6, 6},
    {51, "Light drizzle", 11, 11}, {53, "Drizzle", 11, 11},      {55, "Heavy drizzle", 11, 11},
    {56, "Freezing drizzle", 18, 18}, {57, "Freezing drizzle", 18, 18},
    {61, "Light rain", 12, 12},   {63, "Rain", 12, 12},          {65, "Heavy rain", 15, 15},
    {66, "Freezing rain", 18, 18}, {67, "Freezing rain", 18, 18},
    {71, "Light snow", 24, 24},   {73, "Snow", 24, 24},          {75, "Heavy snow", 27, 27},
    {77, "Snow grains", 24, 24},  {80, "Light showers", 10, 9},  {81, "Showers", 10, 9},
    {82, "Heavy showers", 14, 13}, {85, "Snow showers", 23, 22}, {86, "Heavy snow showers", 26, 25},
    {95, "Thunderstorm", 30, 30}, {96, "Thunderstorm, hail", 30, 30}, {99, "Thunderstorm, hail", 30, 30}};

const Wmo *wmo(const Json &code) {
    auto c = code.integer();
    if (c)
        for (const auto &w : WMO)
            if (w.code == *c) return &w;
    return nullptr;
}

Weather fetchOpenMeteo(const Location &loc, const std::string &units, const std::string &model) {
    std::string url = format(
        "https://api.open-meteo.com/v1/forecast?latitude=%.6f&longitude=%.6f&timezone=auto&forecast_days=7"
        "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,pressure_msl,"
        "wind_speed_10m,wind_direction_10m,wind_gusts_10m"
        "&hourly=precipitation_probability,temperature_2m,weather_code,is_day"
        "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
        "&temperature_unit=%s&wind_speed_unit=%s",
        loc.lat, loc.lon, units == "F" ? "fahrenheit" : "celsius", units == "F" ? "mph" : "kmh");
    if (!model.empty()) url += "&models=" + urlEncode(model);
    return parseOpenMeteo(getJson(url), units);
}

// ================= Met Office Weather DataHub ("Global Spot")
const char *const MET = "https://data.hub.api.metoffice.gov.uk/sitespecific/v0/point/";

const char *metDescription(const Value &code) {
    static const char *const d[] = {
        "Clear night", "Sunny day", "Partly cloudy", "Partly cloudy", "", "Mist", "Fog", "Cloudy", "Overcast",
        "Light rain shower", "Light rain shower", "Drizzle", "Light rain", "Heavy rain shower", "Heavy rain shower",
        "Heavy rain", "Sleet shower", "Sleet shower", "Sleet", "Hail shower", "Hail shower", "Hail",
        "Light snow shower", "Light snow shower", "Light snow", "Heavy snow shower", "Heavy snow shower",
        "Heavy snow", "Thunder shower", "Thunder shower", "Thunder"};
    return (code && *code >= 0 && *code <= 30) ? d[*code] : "";
}

Value temperature(const Json &celsius, const std::string &units) {
    auto c = celsius.num();
    if (!c) return std::nullopt;
    return (int)std::lround(units == "F" ? *c * 9 / 5 + 32 : *c);
}

Value windSpeed(const Json &metresPerSec, const std::string &units) {
    auto v = metresPerSec.num();
    if (!v) return std::nullopt;
    return (int)std::lround(*v * (units == "F" ? 2.23694 : 3.6));
}

// "2026-12-02T14:00Z" (UTC) -> local "HH:MM"
std::string localHour(const std::string &utc) {
    SYSTEMTIME u = {}, l = {};
    int y, mo, d, h, mi;
    if (sscanf_s(utc.c_str(), "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi) != 5) return "";
    u.wYear = (WORD)y; u.wMonth = (WORD)mo; u.wDay = (WORD)d; u.wHour = (WORD)h; u.wMinute = (WORD)mi;
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &u, &l)) return "";
    return format("%02d:%02d", l.wHour, l.wMinute);
}

const Json &series(const Json &doc) { return doc["features"].at(0)["properties"]["timeSeries"]; }

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
    return s;
}

// The daily endpoint has no published sample, so find the first numeric field whose name holds all needles.
const Json &dailyField(const Json &entry, std::initializer_list<const char *> needles) {
    for (size_t i = 0; i < entry.keys.size(); i++) {
        std::string key = lower(entry.keys[i]);
        bool all = entry.items[i].type == Json::Num;
        for (const char *n : needles) all = all && key.find(n) != std::string::npos;
        if (all) return entry.items[i];
    }
    return Json::null();
}

// Records what the daily endpoint returned (no API key in it), so the field names can be checked.
void logDaily(const Json &daily, const Weather &w) {
    const Json &s = series(daily);
    std::string fields;
    for (const auto &k : s.at(0).keys) fields += (fields.empty() ? "" : ", ") + k;
    logInfo(format("Met Office daily: %d entries, fields: %s", (int)s.size(), fields.empty() ? "(none)" : fields.c_str()));
    bool incomplete = s.size() && w.days.empty();
    for (const auto &d : w.days) incomplete = incomplete || !d.max || !d.min || !d.wtype;
    if (incomplete) logWarn("Met Office daily: some expected values were not found; see metoffice_daily.json");
    writeFile(logDir() + L"\\metoffice_daily.json", daily.dump());
}

Weather fetchMetOffice(const Location &loc, const std::string &units, std::string key) {
    if (key.empty()) key = narrow(envVar(L"MET_OFFICE_API_KEY"));
    if (key.empty()) throw MissingKey();
    if (key.find_first_of("\r\n") != std::string::npos) throw std::runtime_error("API key contains a line break");
    std::string query = format("?latitude=%.6f&longitude=%.6f&includeLocationName=true&excludeParameterMetadata=true",
                               loc.lat, loc.lon);
    std::vector<std::string> headers = {"apikey: " + key, "accept: application/json"};
    Json hourly = getJson(std::string(MET) + "hourly" + query, headers, true);
    Json daily = Json::object();
    try { daily = getJson(std::string(MET) + "daily" + query, headers, true); }
    catch (const std::exception &e) { logWarn(std::string("Met Office daily request failed: ") + e.what()); }
    Weather w = parseMetOffice(hourly, daily, units);
    logDaily(daily, w);
    return w;
}

}  // namespace

Weather parseBbc(const Json &forecast, const Json &observation, const std::string &units) {
    const std::string &u = units;
    Weather w;
    const Json &forecasts = forecast["forecasts"];
    for (const auto &f : forecasts.items) {
        const Json &r = f["summary"]["report"];
        if (r.isNull()) continue;
        w.days.push_back({r["localDate"].str(), r["maxTemp" + u].integer(), r["minTemp" + u].integer(),
                          r["weatherType"].integer(), r["precipitationProbabilityInPercent"].integer(),
                          r["weatherTypeText"].str()});
    }

    // Hourly slot closest to now (slots are in the location's local time).
    std::vector<const Json *> hourly;
    for (size_t i = 0; i < 2 && i < forecasts.size(); i++)
        for (const auto &h : forecasts.at(i)["detailed"]["reports"].items) hourly.push_back(&h);
    const std::string now = localStamp("%04d-%02d-%02d %02d:00");
    size_t idx = 0;
    for (size_t i = 0; i < hourly.size(); i++)
        if ((*hourly[i])["localDate"].str() + " " + (*hourly[i])["timeslot"].str() >= now) { idx = i; break; }
    const Json &cur = hourly.empty() ? Json::null() : *hourly[idx];
    for (size_t i = idx; i < hourly.size() && i < idx + 12; i++) {
        const Json &h = *hourly[i];
        w.hours.push_back({h["timeslot"].str(), h["temperature" + u].integer(), h["weatherType"].integer(),
                           h["precipitationProbabilityInPercent"].integer()});
    }

    const Json &today = forecasts.at(0)["summary"]["report"];
    const Json &obs = observation["observations"].at(0);
    w.temp = obs["temperature"][u].integer();
    if (!w.temp) w.temp = cur["temperature" + u].integer();
    w.feels = cur["feelsLikeTemperature" + u].integer();
    w.cond = cur["weatherTypeText"].str();
    w.wtype = cur["weatherType"].integer();
    w.wind = cur[u == "F" ? "windSpeedMph" : "windSpeedKph"].integer();
    w.windUnit = u == "F" ? "mph" : "km/h";
    w.windDir = cur["windDirectionAbbreviation"].str();
    w.gust = cur[u == "F" ? "gustSpeedMph" : "gustSpeedKph"].integer();
    w.humidity = obs["humidityPercent"].integer();
    if (!w.humidity || !*w.humidity) w.humidity = cur["humidity"].integer();
    w.precip = cur["precipitationProbabilityInPercent"].integer();
    w.pressure = cur["pressure"].integer();
    w.sunrise = today["sunrise"].str();
    w.sunset = today["sunset"].str();
    if (w.days.empty() && hourly.empty()) throw std::runtime_error("no forecast in response");
    return w;
}

Weather parseOpenMeteo(const Json &doc, const std::string &units) {
    const Json &cur = doc["current"], &daily = doc["daily"], &hourly = doc["hourly"];
    if (cur.isNull()) throw std::runtime_error("no forecast in response");
    Weather w;
    if (const Wmo *c = wmo(cur["weather_code"])) {
        w.cond = c->text;
        w.wtype = cur["is_day"].integer().value_or(1) ? c->day : c->night;
    }

    const std::string hour = cur["time"].str().substr(0, 13);
    const Json &times = hourly["time"];
    size_t start = 0;
    for (size_t i = 0; i < times.size(); i++)
        if (times.at(i).str().substr(0, 13) == hour) {
            start = i;
            w.precip = hourly["precipitation_probability"].at(i).integer();
            break;
        }
    for (size_t i = start; i < times.size() && i < start + 12; i++) {
        const std::string t = times.at(i).str();
        Hour h;
        h.label = t.size() >= 16 ? t.substr(11, 5) : t;
        h.temp = hourly["temperature_2m"].at(i).integer();
        h.precip = hourly["precipitation_probability"].at(i).integer();
        if (const Wmo *c = wmo(hourly["weather_code"].at(i)))
            h.wtype = hourly["is_day"].at(i).integer().value_or(1) ? c->day : c->night;
        w.hours.push_back(h);
    }

    for (size_t i = 0; i < daily["time"].size(); i++) {
        Day d;
        d.date = daily["time"].at(i).str();
        d.max = daily["temperature_2m_max"].at(i).integer();
        d.min = daily["temperature_2m_min"].at(i).integer();
        d.precip = daily["precipitation_probability_max"].at(i).integer();
        if (const Wmo *c = wmo(daily["weather_code"].at(i))) { d.wtype = c->day; d.cond = c->text; }
        w.days.push_back(d);
    }

    auto hhmm = [&](const char *key) {
        std::string v = daily[key].at(0).str();
        return v.size() >= 16 ? v.substr(11, 5) : std::string();
    };
    w.temp = cur["temperature_2m"].integer();
    w.feels = cur["apparent_temperature"].integer();
    w.wind = cur["wind_speed_10m"].integer();
    w.windUnit = units == "F" ? "mph" : "km/h";
    w.windDir = compass(cur["wind_direction_10m"]);
    w.gust = cur["wind_gusts_10m"].integer();
    w.humidity = cur["relative_humidity_2m"].integer();
    w.pressure = cur["pressure_msl"].integer();
    w.sunrise = hhmm("sunrise");
    w.sunset = hhmm("sunset");
    return w;
}

Weather parseMetOffice(const Json &hourlyDoc, const Json &dailyDoc, const std::string &units) {
    const Json &hours = series(hourlyDoc);
    if (!hours.size()) throw std::runtime_error("no forecast in response");
    SYSTEMTIME t;
    GetSystemTime(&t);
    const std::string now = format("%04d-%02d-%02dT%02d:%02dZ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    size_t idx = 0;   // latest slot not after now (same fixed format, so text order is time order)
    for (size_t i = 0; i < hours.size(); i++)
        if (hours.at(i)["time"].str() <= now) idx = i;

    Weather w;
    for (size_t i = idx; i < hours.size() && i < idx + 12; i++) {
        const Json &h = hours.at(i);
        w.hours.push_back({localHour(h["time"].str()), temperature(h["screenTemperature"], units),
                           h["significantWeatherCode"].integer(), h["probOfPrecipitation"].integer()});
    }

    const std::string today = localStamp("%04d-%02d-%02d");
    for (const auto &e : series(dailyDoc).items) {
        Day d;
        d.date = e["time"].str().substr(0, 10);
        if (d.date < today || w.days.size() >= 10) continue;
        d.wtype = dailyField(e, {"day", "significantweathercode"}).integer();
        if (!d.wtype) d.wtype = dailyField(e, {"significantweathercode"}).integer();
        d.max = temperature(dailyField(e, {"max", "screentemperature"}), units);
        d.min = temperature(dailyField(e, {"min", "screentemperature"}), units);
        d.cond = metDescription(d.wtype);
        d.precip = dailyField(e, {"day", "probabilityofprecipitation"}).integer();
        if (!d.precip) d.precip = dailyField(e, {"probofprecipitation"}).integer();
        w.days.push_back(d);
    }

    const Json &cur = hours.at(idx);
    w.temp = temperature(cur["screenTemperature"], units);
    w.feels = temperature(cur["feelsLikeTemperature"], units);
    w.wtype = cur["significantWeatherCode"].integer();
    w.cond = metDescription(w.wtype);
    w.wind = windSpeed(cur["windSpeed10m"], units);
    w.windUnit = units == "F" ? "mph" : "km/h";
    w.windDir = compass(cur["windDirectionFrom10m"]);
    w.gust = windSpeed(cur["windGustSpeed10m"], units);
    w.humidity = cur["screenRelativeHumidity"].integer();
    w.precip = cur["probOfPrecipitation"].integer();
    if (auto p = cur["mslp"].num()) w.pressure = (int)std::lround(*p / 100);
    return w;
}

Weather fetchWeather(const std::string &provider, const Location &loc, const std::string &units,
                     const std::string &openMeteoModel, const std::string &metKey) {
    if (provider == "bbc") return fetchBbc(loc.geonames, units);
    if (provider == "open") return fetchOpenMeteo(loc, units, openMeteoModel);
    return fetchMetOffice(loc, units, metKey);
}
