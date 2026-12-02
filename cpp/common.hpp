// Strings, logging, HTTPS and the config file shared by the applet and its Configure dialog.
#pragma once
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "json.hpp"

#ifdef _WIN32
using PathString = std::wstring;
std::wstring widen(const std::string &s);
std::string narrow(const std::wstring &w);
std::wstring envVar(const wchar_t *name);
#else
using PathString = std::string;
typedef uint32_t DWORD;   // as in 3dxlinuxlcd.h
typedef uint8_t BYTE;
#endif

std::string format(const char *fmt, ...);

// ---- provided by platform_win.cpp / linux/platform_linux.cpp
std::string envString(const char *name);
PathString configPath();                    // config.json in the user's settings folder
PathString logFile(const char *name);       // a file in the log folder
unsigned long long fileTime(const PathString &path);   // changes when the file does; 0 if missing
bool readFile(const PathString &path, std::string &out);
bool writeFile(const PathString &path, const std::string &data);
void appendLog(const std::string &line);

// ---- time
struct LocalTime { int year, month, day, hour, minute, second; };
uint64_t tickMs();                          // monotonic milliseconds
LocalTime localNow();
LocalTime utcNow();
bool utcToLocal(LocalTime &t);
int weekdayOf(int year, int month, int day);   // 0 = Sunday

void logInfo(const std::string &msg);
void logWarn(const std::string &msg);
void logDebug(const std::string &msg);
extern bool g_debugLog;

struct HttpResponse {
    int status = 0;        // 0: the request itself failed
    std::string body;
    std::string error;     // set when status isn't 200
    bool ok() const { return status == 200; }
};
// HTTPS GET. `headers` are extra "Name: value" lines. Redirects are refused when headers carry secrets.
HttpResponse httpsGet(const std::string &url, const std::vector<std::string> &headers = {}, bool secret = false);
std::string urlEncode(const std::string &s);

// ---- config
struct Location {
    std::string name;
    long long geonames = 0;   // BBC Weather location id
    double lat = 0, lon = 0;  // Met Office / Open-Meteo
};

struct Option { std::string value, label; };

const std::vector<Option> &providers();
const std::vector<std::pair<int, std::string>> &cycleOptions();
std::string providerLabel(const std::string &key);
std::string cycleLabel(int secs);

struct Config {
    std::string provider = "bbc";
    std::string location = "London";                  // place currently shown
    std::vector<std::string> active = {"London"};     // places to show / cycle through
    int cycleSecs = 10;
    std::string units = "C";
    std::string openMeteoModel = "ukmo_seamless";
    std::string metKey;
    std::vector<Location> locations;
    Json raw = Json::object();                        // keeps keys we don't know about

    const Location &find(const std::string &name) const;
    bool isActive(const std::string &name) const;
};

Config loadConfig();
void saveConfig(Config &cfg);
