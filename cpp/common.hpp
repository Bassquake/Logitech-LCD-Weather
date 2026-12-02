// Strings, logging, HTTPS and the config file shared by the applet and its Configure dialog.
#pragma once
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <utility>
#include <vector>
#include "json.hpp"

std::wstring widen(const std::string &s);
std::string narrow(const std::wstring &w);
std::string format(const char *fmt, ...);

std::wstring envVar(const wchar_t *name);
std::wstring configPath();                  // %APPDATA%\Weather\config.json
std::wstring logDir();                      // %LOCALAPPDATA%\Weather (created on demand)
unsigned long long fileTime(const std::wstring &path);  // 0 if missing
bool readFile(const std::wstring &path, std::string &out);
bool writeFile(const std::wstring &path, const std::string &data);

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
