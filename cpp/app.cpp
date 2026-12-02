#include "app.hpp"
#include <thread>
#include "version.h"

namespace {
const Rgb BG_TOP{28, 90, 160}, BG_BOT{8, 24, 48}, FG{245, 245, 245}, DIM{170, 190, 215}, CARD{20, 60, 110},
    HIGHLIGHT{30, 130, 220}, SUNNY{255, 205, 60}, DROPS{120, 190, 255}, TICK{120, 255, 140};
const char *const DEG = "\xC2\xB0";                       // degree sign (UTF-8)
const char *const UP = "\xE2\x86\x91", *const DOWN = "\xE2\x86\x93";

std::string num(const Value &v, const char *suffix = "", const char *missing = "-") {
    return v ? std::to_string(*v) + suffix : missing;
}

std::string dayName(const std::string &date) {   // "2026-12-02" -> "Wed"
    int y, m, d;
    if (sscanf_s(date.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return "";
    SYSTEMTIME t = {};
    t.wYear = (WORD)y; t.wMonth = (WORD)m; t.wDay = (WORD)d;
    FILETIME f;
    if (!SystemTimeToFileTime(&t, &f) || !FileTimeToSystemTime(&f, &t)) return "";
    static const char *const names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    return names[t.wDayOfWeek % 7];
}

void dropLastChar(std::string &s) {   // one whole UTF-8 character
    while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}

void centred(Canvas &c, float cx, float y, const std::string &s, Face f, Rgb col) {
    c.text(cx - c.width(s, f) / 2, y, s, f, col);
}
}  // namespace

App::App(const Config &config) : cfg(config) { restartCycle(); }

void App::reload(const Config &config) {
    cfg = config;
    screen = Screen::Main;
    sel = 0;
    {
        std::lock_guard<std::mutex> lock(shared->m);
        shared->cache.clear();   // the API key or model may have changed
    }
    restartCycle();
    dirty = true;
}

bool App::matches(const Config &o) const {
    bool same = cfg.provider == o.provider && cfg.active == o.active && cfg.cycleSecs == o.cycleSecs &&
                cfg.units == o.units && cfg.openMeteoModel == o.openMeteoModel && cfg.metKey == o.metKey &&
                cfg.locations.size() == o.locations.size();
    for (size_t i = 0; same && i < cfg.locations.size(); i++) {
        const Location &a = cfg.locations[i], &b = o.locations[i];
        same = a.name == b.name && a.geonames == b.geonames && a.lat == b.lat && a.lon == b.lon;
    }
    return same;
}

std::string App::keyFor(const std::string &place) const { return cfg.provider + "|" + place + "|" + cfg.units; }

App::Entry App::entry() const {
    std::lock_guard<std::mutex> lock(shared->m);
    auto it = shared->cache.find(keyFor(cfg.location));
    return it == shared->cache.end() ? Entry() : it->second;
}

void App::restartCycle() { deadline = GetTickCount64() + (ULONGLONG)cfg.cycleSecs * 1000; }

void App::step(int delta) {
    const int n = (int)cfg.active.size();
    if (n > 1) {
        int i = 0;
        for (int k = 0; k < n; k++)
            if (cfg.active[k] == cfg.location) i = k;
        cfg.location = cfg.active[((i + delta) % n + n) % n];
    }
    restartCycle();
    dirty = true;
}

void App::tick() {
    if (screen != Screen::Main || cfg.active.size() < 2) restartCycle();
    else if (GetTickCount64() >= deadline) step(1);
}

// ---- fetching
ULONGLONG App::refreshMillis() const {
    ULONGLONG secs = 15 * 60;
    if (cfg.provider == "met")   // free plan: 360 calls/day, 2 calls per refresh
        secs = std::max<ULONGLONG>(30 * 60, cfg.active.size() * 2 * 86400 / 300);
    return secs * 1000;
}

void App::fetch(std::shared_ptr<Shared> s, Config cfg, Location loc, std::string key) {
    std::shared_ptr<const Weather> data;
    std::string error;
    try {
        data = std::make_shared<const Weather>(
            fetchWeather(cfg.provider, loc, cfg.units, cfg.openMeteoModel, cfg.metKey));
        logInfo("fetched " + cfg.provider + " " + loc.name + ": " + num(data->temp));
    } catch (const MissingKey &) {
        error = "No Met Office API key";
        logWarn("Met Office selected but met_office_api_key is empty");
    } catch (const std::exception &e) {
        logWarn(std::string("fetch failed: ") + e.what());
        error = "Offline - " + std::string(e.what()).substr(0, 40);
    }
    std::lock_guard<std::mutex> lock(s->m);
    Entry &old = s->cache[key];
    if (data) { old.data = data; old.error.clear(); }
    else old.error = old.data ? "" : error;   // keep showing the last good data if a refresh fails
    old.at = GetTickCount64();
    s->fetching = false;
    s->changed = true;
}

void App::maybeRefresh() {
    std::lock_guard<std::mutex> lock(shared->m);
    if (shared->fetching) return;
    std::vector<std::string> order = {cfg.location};   // current place first
    for (const auto &n : cfg.active)
        if (n != cfg.location) order.push_back(n);
    const ULONGLONG now = GetTickCount64();
    for (const auto &name : order) {
        const std::string key = keyFor(name);
        auto it = shared->cache.find(key);
        if (it != shared->cache.end() && now - it->second.at <= (it->second.data ? refreshMillis() : 60000)) continue;
        shared->fetching = true;
        try { std::thread(&App::fetch, shared, cfg, cfg.find(name), key).detach(); }
        catch (const std::exception &e) { shared->fetching = false; logWarn(e.what()); }
        return;
    }
}

void App::fetchNow() { fetch(shared, cfg, cfg.find(cfg.location), keyFor(cfg.location)); }

bool App::takeDirty() {
    bool changed;
    {
        std::lock_guard<std::mutex> lock(shared->m);
        changed = shared->changed;
        shared->changed = false;
    }
    bool d = dirty || changed;
    dirty = false;
    return d;
}

// ---- settings screens
std::vector<App::Row> App::settingsRows() const {
    const size_t n = cfg.active.size();
    std::vector<Row> rows = {
        {"source", "Weather source", providerLabel(cfg.provider)},
        {"places", "Places", n == 1 ? cfg.active[0] : std::to_string(n) + " places"},
        {"cycle", "Cycle every", n > 1 ? cycleLabel(cfg.cycleSecs) : "n/a"},
        {"units", "Units", DEG + cfg.units}};
    if (cfg.provider == "met") rows.push_back({"key", "Met Office API key", cfg.metKey.empty() ? "not set" : "set"});
    rows.push_back({"back", "Back", ""});
    return rows;
}

void App::openPicker(Pick p, const std::string &title, std::vector<Option> opts, const std::string &current) {
    pick = p;
    pickTitle = title;
    options = std::move(opts);
    sel = 0;
    for (size_t i = 0; i < options.size(); i++)
        if (options[i].value == current) sel = (int)i;
    screen = Screen::Picker;
}

void App::togglePlace(const std::string &name) {
    if (cfg.isActive(name)) {
        if (cfg.active.size() > 1) {
            cfg.active.erase(std::find(cfg.active.begin(), cfg.active.end(), name));
            if (cfg.location == name) cfg.location = cfg.active.front();
        }
    } else {
        cfg.active.push_back(name);
    }
    std::vector<std::string> ordered;
    for (const auto &l : cfg.locations)
        if (cfg.isActive(l.name)) ordered.push_back(l.name);
    cfg.active = ordered;
}

void App::activate() {
    if (screen == Screen::Picker) {
        const std::string value = options[sel].value;
        if (pick == Pick::Places) {
            togglePlace(value);
            saveConfig(cfg);
        } else {
            if (pick == Pick::Provider) cfg.provider = value;
            if (pick == Pick::Cycle) cfg.cycleSecs = atoi(value.c_str());
            if (pick == Pick::Units) cfg.units = value;
            saveConfig(cfg);
            screen = Screen::Settings;
            sel = 0;
        }
    } else if (screen == Screen::Settings) {
        const std::string id = settingsRows()[sel].id;
        if (id == "source") {
            openPicker(Pick::Provider, "Weather source", providers(), cfg.provider);
        } else if (id == "places") {
            std::vector<Option> o;
            for (const auto &l : cfg.locations) o.push_back({l.name, l.name});
            openPicker(Pick::Places, "Places (OK toggles)", o, "");
        } else if (id == "cycle" && cfg.active.size() > 1) {
            std::vector<Option> o;
            for (const auto &c : cycleOptions()) o.push_back({std::to_string(c.first), c.second});
            openPicker(Pick::Cycle, "Cycle every", o, std::to_string(cfg.cycleSecs));
        } else if (id == "units") {
            openPicker(Pick::Units, "Units", {{"C", std::string("Celsius (") + DEG + "C)"},
                                              {"F", std::string("Fahrenheit (") + DEG + "F)"}}, cfg.units);
        } else if (id == "back") {
            screen = Screen::Main;
        }
        // the Met Office API key is typed into the Configure dialog (no keyboard on the LCD)
    } else {
        screen = Screen::Settings;
        sel = 0;
    }
    dirty = true;
}

void App::back() {
    screen = screen == Screen::Picker ? Screen::Settings : Screen::Main;
    sel = 0;
    dirty = true;
}

void App::key(DWORD b) {
    if (screen == Screen::Main && (b == BTN_LEFT || b == BTN_RIGHT)) {
        step(b == BTN_RIGHT ? 1 : -1);
        return;
    }
    if (screen == Screen::Main && (b == BTN_UP || b == BTN_DOWN)) {
        hourlyPage = !hourlyPage;
        dirty = true;
        return;
    }
    if (b == BTN_MENU) {
        screen = screen == Screen::Main ? Screen::Settings : Screen::Main;
        sel = 0;
    } else if (b == BTN_OK || (b == BTN_RIGHT && screen != Screen::Main)) {
        activate();
    } else if (b == BTN_CANCEL || b == BTN_LEFT) {
        back();
    } else if ((b == BTN_UP || b == BTN_DOWN) && screen != Screen::Main) {
        const int n = (int)(screen == Screen::Picker ? options.size() : settingsRows().size());
        sel = (sel + (b == BTN_DOWN ? 1 : n - 1)) % n;
    }
    dirty = true;
}

// ---- drawing
void App::render(Canvas &c) {
    c.gradient(BG_TOP, BG_BOT);
    if (screen == Screen::Main) drawMain(c);
    else drawList(c);
}

void App::drawHeader(Canvas &c) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    const std::string clock = format("%02d:%02d", t.wHour, t.wMinute);
    const float cw = c.width(clock, Face::Mid);
    c.text(LCD_W - 14 - cw, 8, clock, Face::Mid, DIM);
    float right = LCD_W - 14 - cw - 8;
    if (cfg.active.size() > 1) {
        size_t i = std::find(cfg.active.begin(), cfg.active.end(), cfg.location) - cfg.active.begin();
        const std::string tag = format("%d/%d", (int)i + 1, (int)cfg.active.size());
        const float tw = c.width(tag, Face::Small);
        c.text(right - tw, 11, tag, Face::Small, DIM);
        right -= tw + 8;
    }
    std::string name = cfg.find(cfg.location).name;
    while (!name.empty() && c.width(name, Face::MidBold) > right - 14) dropLastChar(name);
    c.text(14, 8, name, Face::MidBold, FG);
}

void App::drawMain(Canvas &c) {
    drawHeader(c);
    const Entry e = entry();
    if (!e.data) {
        const std::string msg = e.error.empty() ? "Loading " + providerLabel(cfg.provider) + "..." : e.error;
        c.text(14, 100, msg, Face::Mid, FG);
        if (msg == "No Met Office API key") {
            c.text(14, 128, "In LCD Manager, select Weather", Face::Small, DIM);
            c.text(14, 144, "and click Configure to enter one.", Face::Small, DIM);
        }
        c.text(14, 212, "OK or Menu: settings", Face::Small, DIM);
        return;
    }
    const Weather &w = *e.data;
    if (hourlyPage) {
        drawHourly(c, w);
        return;
    }
    const std::string u = DEG + cfg.units;
    c.text(12, 24, w.temp ? std::to_string(*w.temp) + u : "--", Face::Temp, FG);
    c.icon(w.wtype, 216, 28, 92);
    c.text(14, 92, w.cond, Face::MidBold, FG);
    if (w.feels) c.text(14, 114, "Feels like " + std::to_string(*w.feels) + u, Face::Mid, DIM);
    if (!w.sunrise.empty() || !w.sunset.empty()) {
        const std::string sun = std::string(UP) + " " + (w.sunrise.empty() ? "--:--" : w.sunrise) + "  " + DOWN +
                                " " + (w.sunset.empty() ? "--:--" : w.sunset);
        c.text(LCD_W - 14 - c.width(sun, Face::Small), 118, sun, Face::Small, SUNNY);
    }
    const std::string wind = w.wind ? w.windDir + " " + std::to_string(*w.wind) + " " + w.windUnit : "-";
    c.text(14, 136, "Wind " + wind + "    Humidity " + num(w.humidity, "%") + "    Rain " + num(w.precip, "%"),
           Face::Small, DIM);

    // next four days
    const int cw = (LCD_W - 16) / 4;
    for (size_t i = 1; i < w.days.size() && i < 5; i++) {
        const Day &day = w.days[i];
        const float x = (float)(8 + (i - 1) * cw);
        c.box(x + 2, 156, x + cw - 2, 232, 8, CARD);
        centred(c, x + cw / 2.0f, 160, dayName(day.date), Face::Small, FG);
        c.icon(day.wtype, x + cw / 2.0f - 17, 176, 34);
        centred(c, x + cw / 2.0f, 214, num(day.max, DEG) + " " + num(day.min, DEG), Face::Small, DIM);
    }
}

// Next 8 hours as a 4x2 grid: time, icon, temperature, chance of rain.
void App::drawHourly(Canvas &c, const Weather &w) {
    if (w.hours.empty()) {
        c.text(14, 100, "No hourly forecast available", Face::Mid, FG);
        return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    const std::string thisHour = format("%02d", t.wHour);
    const int cw = (LCD_W - 16) / 4, ch = 94;
    for (size_t i = 0; i < w.hours.size() && i < 8; i++) {
        const Hour &h = w.hours[i];
        const float x = (float)(8 + (i % 4) * cw), y = (float)(34 + (i / 4) * (ch + 6)), mid = x + cw / 2.0f;
        c.box(x + 2, y, x + cw - 2, y + ch, 8, CARD);
        const bool now = i == 0 && h.label.compare(0, 2, thisHour) == 0;
        centred(c, mid, y + 4, now ? "Now" : h.label, Face::Small, FG);
        c.icon(h.wtype, mid - 18, y + 20, 36);
        centred(c, mid, y + 58, num(h.temp, DEG), Face::MidBold, FG);
        if (h.precip) centred(c, mid, y + 77, num(h.precip, "%"), Face::Small, DROPS);
    }
}

void App::drawList(Canvas &c) {
    std::string title = "Settings";
    std::vector<std::string> labels, values;
    std::vector<bool> ticks;
    if (screen == Screen::Picker) {
        title = pickTitle;
        for (const auto &o : options) {
            labels.push_back(o.label);
            values.push_back("");
            ticks.push_back(pick == Pick::Places && cfg.isActive(o.value));
        }
    } else {
        for (const auto &r : settingsRows()) {
            labels.push_back(r.label);
            values.push_back(r.value);
            ticks.push_back(false);
        }
    }
    c.text(14, 8, title, title.size() < 14 ? Face::Big : Face::MidBold, FG);
    const int per = 7, n = (int)labels.size();
    const int top = std::max(0, std::min(sel - per / 2, n - per));
    for (int i = top; i < std::min(n, top + per); i++) {
        const float y = (float)(54 + (i - top) * 24);
        if (i == sel) c.box(8, y - 2, LCD_W - 8, y + 22, 6, HIGHLIGHT);
        c.text(16, y, labels[i], Face::Mid, FG);
        if (ticks[i]) {
            const float x = LCD_W - 34;
            c.line({{x, y + 11}, {x + 5, y + 17}, {x + 15, y + 4}}, 3, TICK);
        }
        if (!values[i].empty())
            c.text(LCD_W - 16 - c.width(values[i], Face::Mid), y, values[i], Face::Mid, i == sel ? FG : DIM);
    }
    c.text(14, 224, "OK select   Cancel back   Menu exit", Face::Small, DIM);
    const std::string version = "v" VER_STR;
    c.text(LCD_W - 10 - c.width(version, Face::Small), 224, version, Face::Small, DIM);
}
