// Weather sources. Each returns the same Weather structure, which the LCD screens draw.
#pragma once
#include <optional>
#include <stdexcept>
#include "common.hpp"

using Value = std::optional<int>;

struct Hour { std::string label; Value temp, wtype, precip; };
struct Day { std::string date; Value max, min, wtype, precip; std::string cond; };

struct Weather {
    Value temp, feels, wtype, wind, gust, humidity, precip, pressure;
    std::string cond, windUnit, windDir, sunrise, sunset;
    std::vector<Hour> hours;   // from the current hour, up to 12
    std::vector<Day> days;     // from today
};

struct MissingKey : std::runtime_error {
    MissingKey() : std::runtime_error("Met Office needs an API key") {}
};

// Pure parsers (testable offline).
Weather parseBbc(const Json &forecast, const Json &observation, const std::string &units);
Weather parseOpenMeteo(const Json &doc, const std::string &units);
Weather parseMetOffice(const Json &hourly, const Json &daily, const std::string &units);

// Fetches from the chosen source; throws on failure.
Weather fetchWeather(const std::string &provider, const Location &loc, const std::string &units,
                     const std::string &openMeteoModel, const std::string &metKey);
