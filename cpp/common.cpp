#include "common.hpp"
#include <winhttp.h>
#include <algorithm>
#include <cstdarg>
#include <mutex>

bool g_debugLog = false;

std::wstring widen(const std::string &s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string narrow(const std::wstring &w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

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

std::wstring envVar(const wchar_t *name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return L"";
    std::wstring v(n, 0);
    n = GetEnvironmentVariableW(name, &v[0], n);
    v.resize(n);
    return v;
}

static std::wstring appDir(const wchar_t *var) {
    std::wstring base = envVar(var);
    std::wstring dir = (base.empty() ? L"." : base) + L"\\Weather";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring configPath() { return appDir(L"APPDATA") + L"\\config.json"; }
std::wstring logDir() { return appDir(L"LOCALAPPDATA"); }

unsigned long long fileTime(const std::wstring &path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return ((unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}

bool readFile(const std::wstring &path, std::string &out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    out.clear();
    char buf[8192];
    DWORD got = 0;
    BOOL ok;
    while ((ok = ReadFile(h, buf, sizeof buf, &got, nullptr)) && got && out.size() < (8u << 20))
        out.append(buf, got);
    CloseHandle(h);
    return ok != 0;
}

// Written to a temporary file first so a reader never sees half a file.
bool writeFile(const std::wstring &path, const std::string &data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size();
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// ---- logging
static void logLine(const char *level, const std::string &msg) {
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    std::wstring path = logDir() + L"\\weather.log";
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeLow > (1u << 20))
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::string line = format("%04d-%02d-%02d %02d:%02d:%02d,%03d %s weather: %s\r\n", t.wYear, t.wMonth, t.wDay,
                              t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, level, msg.c_str());
    DWORD put;
    WriteFile(h, line.data(), (DWORD)line.size(), &put, nullptr);
    CloseHandle(h);
}

void logInfo(const std::string &msg) { logLine("INFO", msg); }
void logWarn(const std::string &msg) { logLine("WARNING", msg); }
void logDebug(const std::string &msg) { if (g_debugLog) logLine("DEBUG", msg); }

// ---- HTTPS (WinHTTP, part of Windows)
std::string urlEncode(const std::string &s) {
    std::string o;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
        else o += format("%%%02X", c);
    }
    return o;
}

HttpResponse httpsGet(const std::string &url, const std::vector<std::string> &headers, bool secret) {
    HttpResponse r;
    std::wstring wurl = widen(url);
    URL_COMPONENTS u = {};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) {
        r.error = "bad URL";
        return r;
    }
    std::wstring host(u.lpszHostName, u.dwHostNameLength);
    std::wstring path(u.lpszUrlPath, u.dwUrlPathLength + u.dwExtraInfoLength);

    HINTERNET ses = nullptr, con = nullptr, req = nullptr;
    auto fail = [&](const char *what) { r.status = 0; r.error = format("%s failed (error %lu)", what, GetLastError()); };
    do {
        ses = WinHttpOpen(L"LCDWeather/1.0 (personal LCD applet)", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!ses) { fail("WinHttpOpen"); break; }
        WinHttpSetTimeouts(ses, 20000, 20000, 20000, 20000);
        con = WinHttpConnect(ses, host.c_str(), u.nPort, 0);
        if (!con) { fail("connect"); break; }
        req = WinHttpOpenRequest(con, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!req) { fail("request"); break; }
        DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_GZIP;   // gzip only: WinHTTP chokes on some "deflate"
        WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof decompress);
        if (secret) {
            DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
        }
        std::wstring extra;
        for (const auto &h : headers) extra += widen(h) + L"\r\n";
        if (!WinHttpSendRequest(req, extra.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extra.c_str(),
                                extra.empty() ? 0 : (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(req, nullptr)) {
            fail("network request");
            break;
        }
        DWORD status = 0, len = sizeof status;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &len, WINHTTP_NO_HEADER_INDEX);
        r.status = (int)status;
        for (;;) {
            char buf[16384];
            DWORD got = 0;
            if (!WinHttpReadData(req, buf, sizeof buf, &got)) { fail("reading response"); break; }
            if (!got) break;
            r.body.append(buf, got);
            if (r.body.size() > (8u << 20)) { r.status = 0; r.error = "response too large"; break; }
        }
        if (r.status && r.status != 200) r.error = format("HTTP %d", r.status);
    } while (false);
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    return r;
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
    if (!writeFile(configPath(), c.raw.dump())) logWarn(format("saving config failed (error %lu)", GetLastError()));
}
