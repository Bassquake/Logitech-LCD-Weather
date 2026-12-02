// The applet itself: screens, input, background fetching.
//
// Screens: main (weather for the current place), settings, and picker (a list of options). With several
// active places the main screen cycles through them; Left/Right step by hand, Up/Down switch between the
// current conditions and the next 8 hours.
#pragma once
#include <map>
#include <memory>
#include <mutex>
#include "canvas.hpp"

enum Button : DWORD {   // LGLCDBUTTON_* values
    BTN_LEFT = 0x0100, BTN_RIGHT = 0x0200, BTN_OK = 0x0400, BTN_CANCEL = 0x0800,
    BTN_UP = 0x1000, BTN_DOWN = 0x2000, BTN_MENU = 0x4000
};

class App {
public:
    explicit App(const Config &cfg);

    void reload(const Config &cfg);   // after the Configure dialog saved
    bool matches(const Config &other) const;   // same settings (ignoring the place on screen)?
    void key(DWORD button);
    void tick();                      // cycle timer
    void maybeRefresh();              // start one background fetch if something is stale
    void render(Canvas &c);
    bool takeDirty();                 // true once if the screen needs redrawing
    void invalidate() { dirty = true; }

    // Fetches the current place on the calling thread (used by the render test).
    void fetchNow();

private:
    enum class Screen { Main, Settings, Picker };
    enum class Pick { Provider, Places, Cycle, Units };
    struct Entry {
        std::shared_ptr<const Weather> data;
        std::string error;
        ULONGLONG at = 0;
    };
    struct Shared {   // touched by the fetch thread; outlives the App if a fetch is still running
        std::mutex m;
        std::map<std::string, Entry> cache;   // provider|place|units
        bool fetching = false, changed = false;
    };
    struct Row { std::string id, label, value; };

    Config cfg;
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    Screen screen = Screen::Main;
    Pick pick = Pick::Provider;
    std::string pickTitle;
    std::vector<Option> options;
    int sel = 0;
    bool dirty = true, hourlyPage = false;
    ULONGLONG deadline = 0;

    std::string keyFor(const std::string &place) const;
    Entry entry() const;
    void step(int delta);
    void restartCycle();
    ULONGLONG refreshMillis() const;
    static void fetch(std::shared_ptr<Shared> s, Config cfg, Location loc, std::string key);

    std::vector<Row> settingsRows() const;
    void openPicker(Pick p, const std::string &title, std::vector<Option> opts, const std::string &current);
    void togglePlace(const std::string &name);
    void activate();
    void back();

    void drawHeader(Canvas &c);
    void drawMain(Canvas &c);
    void drawHourly(Canvas &c, const Weather &w);
    void drawList(Canvas &c);
};
