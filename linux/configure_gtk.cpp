// Configure dialog for Linux, using the desktop's GTK 3 (loaded at run time, so building needs no
// development packages). Same contents as the Windows dialog.
#include <algorithm>
#include <cstdio>
#include <dlfcn.h>
#include "places.hpp"
#include "platform_linux.hpp"
#include "version.h"

namespace {

typedef void Widget;
typedef void (*Callback)();

#define GTK_FUNCTIONS(X)                                                                          \
    X(int, gtk_init_check, (int *, char ***))                                                     \
    X(void, gtk_main, ())                                                                         \
    X(void, gtk_main_quit, ())                                                                    \
    X(Widget *, gtk_window_new, (int))                                                            \
    X(void, gtk_window_set_title, (Widget *, const char *))                                       \
    X(void, gtk_window_set_resizable, (Widget *, int))                                            \
    X(void, gtk_window_set_position, (Widget *, int))                                             \
    X(void, gtk_window_set_icon_name, (Widget *, const char *))                                   \
    X(void, gtk_container_add, (Widget *, Widget *))                                              \
    X(void, gtk_container_set_border_width, (Widget *, unsigned))                                 \
    X(void, gtk_container_foreach, (Widget *, void (*)(Widget *, void *), void *))                \
    X(Widget *, gtk_grid_new, ())                                                                 \
    X(void, gtk_grid_attach, (Widget *, Widget *, int, int, int, int))                            \
    X(void, gtk_grid_set_row_spacing, (Widget *, unsigned))                                       \
    X(void, gtk_grid_set_column_spacing, (Widget *, unsigned))                                    \
    X(Widget *, gtk_box_new, (int, int))                                                          \
    X(void, gtk_box_pack_start, (Widget *, Widget *, int, int, unsigned))                         \
    X(Widget *, gtk_label_new, (const char *))                                                    \
    X(void, gtk_widget_set_halign, (Widget *, int))                                               \
    X(void, gtk_widget_set_valign, (Widget *, int))                                               \
    X(void, gtk_widget_set_margin_start, (Widget *, int))                                         \
    X(void, gtk_widget_set_size_request, (Widget *, int, int))                                    \
    X(void, gtk_widget_set_sensitive, (Widget *, int))                                            \
    X(void, gtk_widget_set_hexpand, (Widget *, int))                                              \
    X(void, gtk_widget_show_all, (Widget *))                                                      \
    X(void, gtk_widget_destroy, (Widget *))                                                       \
    X(void, gtk_widget_grab_focus, (Widget *))                                                    \
    X(void *, gtk_widget_get_style_context, (Widget *))                                           \
    X(void, gtk_style_context_add_class, (void *, const char *))                                  \
    X(Widget *, gtk_radio_button_new_with_label_from_widget, (Widget *, const char *))            \
    X(void, gtk_toggle_button_set_active, (Widget *, int))                                        \
    X(int, gtk_toggle_button_get_active, (Widget *))                                              \
    X(Widget *, gtk_entry_new, ())                                                                \
    X(void, gtk_entry_set_text, (Widget *, const char *))                                         \
    X(const char *, gtk_entry_get_text, (Widget *))                                               \
    X(void, gtk_entry_set_width_chars, (Widget *, int))                                           \
    X(Widget *, gtk_list_box_new, ())                                                             \
    X(void, gtk_list_box_insert, (Widget *, Widget *, int))                                       \
    X(void, gtk_list_box_select_row, (Widget *, Widget *))                                        \
    X(Widget *, gtk_list_box_get_row_at_index, (Widget *, int))                                   \
    X(Widget *, gtk_list_box_get_selected_row, (Widget *))                                        \
    X(int, gtk_list_box_row_get_index, (Widget *))                                                \
    X(void, gtk_list_box_set_activate_on_single_click, (Widget *, int))                           \
    X(Widget *, gtk_scrolled_window_new, (void *, void *))                                        \
    X(void, gtk_scrolled_window_set_shadow_type, (Widget *, int))                                 \
    X(Widget *, gtk_combo_box_text_new, ())                                                       \
    X(void, gtk_combo_box_text_append_text, (Widget *, const char *))                             \
    X(void, gtk_combo_box_text_remove_all, (Widget *))                                            \
    X(void, gtk_combo_box_set_active, (Widget *, int))                                            \
    X(int, gtk_combo_box_get_active, (Widget *))                                                  \
    X(Widget *, gtk_button_new_with_label, (const char *))                                        \
    X(Widget *, gtk_message_dialog_new, (Widget *, int, int, int, const char *, ...))             \
    X(int, gtk_dialog_run, (Widget *))                                                            \
    X(unsigned long, g_signal_connect_data, (void *, const char *, Callback, void *, void *, int))

#define GTK_TEST_FUNCTIONS(X)                                                                     \
    X(Widget *, gtk_offscreen_window_new, ())                                                     \
    X(void *, gtk_offscreen_window_get_pixbuf, (Widget *))                                        \
    X(int, gtk_events_pending, ())                                                                \
    X(int, gtk_main_iteration, ())                                                                \
    X(int, gdk_pixbuf_save, (void *, const char *, const char *, void **, ...))

#define DECLARE(ret, name, args) ret (*name) args = nullptr;
GTK_FUNCTIONS(DECLARE)
#ifdef WEATHER_TEST
GTK_TEST_FUNCTIONS(DECLARE)
#endif
#undef DECLARE

bool loadGtk() {
    void *lib = dlopen("libgtk-3.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!lib) return false;
    bool ok = true;
#define LOAD(ret, name, args) ok = (name = reinterpret_cast<ret (*) args>(dlsym(lib, #name))) != nullptr && ok;
    GTK_FUNCTIONS(LOAD)
#ifdef WEATHER_TEST
    GTK_TEST_FUNCTIONS(LOAD)
#endif
#undef LOAD
    return ok;
}

enum { HORIZONTAL = 0, VERTICAL = 1, ALIGN_START = 1, ALIGN_END = 2, SHADOW_IN = 1, POS_CENTER = 1 };
enum { MSG_INFO = 0, MSG_QUESTION = 2, MSG_ERROR = 3, BUTTONS_OK = 1, BUTTONS_YES_NO = 4, RESPONSE_YES = -8 };

struct Dialog {
    Config cfg = loadConfig();
    std::vector<Found> found;
    Widget *window = nullptr, *source[3] = {}, *key = nullptr, *places = nullptr, *saved = nullptr,
           *query = nullptr, *results = nullptr, *cycle = nullptr, *celsius = nullptr, *fahrenheit = nullptr;

    void connect(Widget *w, const char *signal, void (*fn)(Widget *, Dialog *)) {
        g_signal_connect_data(w, signal, reinterpret_cast<Callback>(fn), this, nullptr, 0);
    }

    Widget *button(const char *text, void (*fn)(Widget *, Dialog *)) {
        Widget *b = gtk_button_new_with_label(text);
        connect(b, "clicked", fn);
        return b;
    }

    static Widget *label(const char *text) {
        Widget *l = gtk_label_new(text);
        gtk_widget_set_halign(l, ALIGN_START);
        gtk_widget_set_valign(l, ALIGN_START);
        return l;
    }

    static Widget *scrolled(Widget *child, int height) {
        Widget *s = gtk_scrolled_window_new(nullptr, nullptr);
        gtk_scrolled_window_set_shadow_type(s, SHADOW_IN);
        gtk_widget_set_size_request(s, 340, height);
        gtk_widget_set_hexpand(s, 1);
        gtk_container_add(s, child);
        return s;
    }

    static void destroyChild(Widget *child, void *) { gtk_widget_destroy(child); }

    static void fillList(Widget *list, const std::vector<std::string> &items, int select) {
        gtk_container_foreach(list, destroyChild, nullptr);
        for (const auto &text : items) {
            Widget *l = label(text.c_str());
            gtk_widget_set_margin_start(l, 6);
            gtk_list_box_insert(list, l, -1);
        }
        gtk_widget_show_all(list);
        if (Widget *row = gtk_list_box_get_row_at_index(list, select)) gtk_list_box_select_row(list, row);
    }

    static int selected(Widget *list) {
        Widget *row = gtk_list_box_get_selected_row(list);
        return row ? gtk_list_box_row_get_index(row) : -1;
    }

    std::vector<std::string> spare() const {
        std::vector<std::string> s;
        for (const auto &l : cfg.locations)
            if (!cfg.isActive(l.name)) s.push_back(l.name);
        return s;
    }

    void updateState() {
        gtk_widget_set_sensitive(key, gtk_toggle_button_get_active(source[1]));
        gtk_widget_set_sensitive(cycle, cfg.active.size() > 1);
    }

    void refresh(const std::string &select = "") {
        int sel = 0;
        for (size_t i = 0; i < cfg.active.size(); i++)
            if (cfg.active[i] == select) sel = (int)i;
        fillList(places, cfg.active, sel);
        gtk_combo_box_text_remove_all(saved);
        for (const auto &n : spare()) gtk_combo_box_text_append_text(saved, n.c_str());
        gtk_combo_box_set_active(saved, 0);
        updateState();
    }

    int message(int type, int buttons, const std::string &text) {
        Widget *d = gtk_message_dialog_new(window, 1 /* modal */, type, buttons, "%s", text.c_str());
        const int response = gtk_dialog_run(d);
        gtk_widget_destroy(d);
        return response;
    }

    void move(int delta) {
        const int i = selected(places), j = i + delta;
        if (i < 0 || j < 0 || j >= (int)cfg.active.size()) return;
        std::swap(cfg.active[i], cfg.active[j]);
        refresh(cfg.active[j]);
    }

    void remove() {
        const int i = selected(places);
        if (i < 0 || i >= (int)cfg.active.size()) return;
        if (cfg.active.size() == 1) {
            message(MSG_INFO, BUTTONS_OK, "At least one place is needed.");
            return;
        }
        cfg.active.erase(cfg.active.begin() + i);
        refresh();
    }

    void addSaved() {
        const int i = gtk_combo_box_get_active(saved);
        const auto names = spare();
        if (i < 0 || i >= (int)names.size()) return;
        cfg.active.push_back(names[i]);
        refresh(names[i]);
    }

    void search() {
        std::string text = gtk_entry_get_text(query);
        const size_t a = text.find_first_not_of(" \t"), b = text.find_last_not_of(" \t");
        if (a == std::string::npos) return;
        text = text.substr(a, b - a + 1);
        try {
            found = searchPlaces(text);
        } catch (const std::exception &e) {
            message(MSG_ERROR, BUTTONS_OK, std::string("Place search failed:\n") + e.what());
            return;
        }
        std::vector<std::string> labels;
        for (const auto &f : found) labels.push_back(f.label);
        if (labels.empty()) labels.push_back("(no places found)");
        fillList(results, labels, 0);
    }

    void addFound() {
        const int i = selected(results);
        if (i < 0 || i >= (int)found.size()) return;
        refresh(addPlace(cfg, found[i]));
    }

    void save() {
        const bool met = gtk_toggle_button_get_active(source[1]);
        std::string k = gtk_entry_get_text(key);
        const size_t a = k.find_first_not_of(" \t"), b = k.find_last_not_of(" \t");
        k = a == std::string::npos ? "" : k.substr(a, b - a + 1);
        if (met && k.empty() &&
            message(MSG_QUESTION, BUTTONS_YES_NO, "Met Office needs an API key and none is entered.\nSave anyway?") !=
                RESPONSE_YES)
            return;
        cfg.provider = met ? "met" : gtk_toggle_button_get_active(source[2]) ? "open" : "bbc";
        cfg.metKey = k;
        cfg.units = gtk_toggle_button_get_active(fahrenheit) ? "F" : "C";
        const int c = gtk_combo_box_get_active(cycle);
        if (c >= 0 && c < (int)cycleOptions().size()) cfg.cycleSecs = cycleOptions()[c].first;
        if (!cfg.isActive(cfg.location)) cfg.location = cfg.active.front();
        saveConfig(cfg);
        gtk_widget_destroy(window);
    }

    void build() {
        window = gtk_window_new(0);
#ifdef WEATHER_TEST
        if (!envString("WEATHER_SNAPSHOT").empty()) window = gtk_offscreen_window_new();
        else
#endif
        {
            gtk_window_set_title(window, "Weather - Configure");
            gtk_window_set_resizable(window, 0);
            gtk_window_set_position(window, POS_CENTER);
            gtk_window_set_icon_name(window, "weather-few-clouds");
        }
        gtk_container_set_border_width(window, 12);
        connect(window, "destroy", [](Widget *, Dialog *) { gtk_main_quit(); });
        Widget *grid = gtk_grid_new();
        gtk_grid_set_row_spacing(grid, 8);
        gtk_grid_set_column_spacing(grid, 10);
        gtk_container_add(window, grid);

        // source, with the API key directly under Met Office
        const char *names[3] = {"BBC Weather - no key needed", "Met Office - needs a free DataHub API key",
                                "Open-Meteo - no key needed (UK Met Office model)"};
        Widget *sources = gtk_box_new(VERTICAL, 4);
        for (int i = 0; i < 3; i++) {
            source[i] = gtk_radio_button_new_with_label_from_widget(i ? source[0] : nullptr, names[i]);
            gtk_box_pack_start(sources, source[i], 0, 0, 0);
            if (i == 1) {
                Widget *row = gtk_box_new(HORIZONTAL, 8);
                gtk_widget_set_margin_start(row, 24);
                gtk_box_pack_start(row, gtk_label_new("API key"), 0, 0, 0);
                key = gtk_entry_new();
                gtk_entry_set_width_chars(key, 36);
                gtk_entry_set_text(key, cfg.metKey.c_str());
                gtk_box_pack_start(row, key, 1, 1, 0);
                gtk_box_pack_start(sources, row, 0, 0, 0);
            }
        }
        gtk_toggle_button_set_active(source[cfg.provider == "met" ? 1 : cfg.provider == "open" ? 2 : 0], 1);
        for (auto *s : source) connect(s, "toggled", [](Widget *, Dialog *d) { d->updateState(); });
        gtk_grid_attach(grid, label("Weather source"), 0, 0, 1, 1);
        gtk_grid_attach(grid, sources, 1, 0, 2, 1);

        places = gtk_list_box_new();
        Widget *buttons = gtk_box_new(VERTICAL, 4);
        gtk_box_pack_start(buttons, button("Move up", [](Widget *, Dialog *d) { d->move(-1); }), 0, 0, 0);
        gtk_box_pack_start(buttons, button("Move down", [](Widget *, Dialog *d) { d->move(1); }), 0, 0, 0);
        gtk_box_pack_start(buttons, button("Remove", [](Widget *, Dialog *d) { d->remove(); }), 0, 0, 0);
        gtk_grid_attach(grid, label("Places to show"), 0, 1, 1, 1);
        gtk_grid_attach(grid, scrolled(places, 110), 1, 1, 1, 1);
        gtk_grid_attach(grid, buttons, 2, 1, 1, 1);

        saved = gtk_combo_box_text_new();
        gtk_grid_attach(grid, label("Add saved place"), 0, 2, 1, 1);
        gtk_grid_attach(grid, saved, 1, 2, 1, 1);
        gtk_grid_attach(grid, button("Add", [](Widget *, Dialog *d) { d->addSaved(); }), 2, 2, 1, 1);

        query = gtk_entry_new();
        connect(query, "activate", [](Widget *, Dialog *d) { d->search(); });
        gtk_grid_attach(grid, label("Find a new place"), 0, 3, 1, 1);
        gtk_grid_attach(grid, query, 1, 3, 1, 1);
        gtk_grid_attach(grid, button("Search", [](Widget *, Dialog *d) { d->search(); }), 2, 3, 1, 1);

        results = gtk_list_box_new();
        gtk_list_box_set_activate_on_single_click(results, 0);
        g_signal_connect_data(results, "row-activated",
                              reinterpret_cast<Callback>(+[](Widget *, Widget *, Dialog *d) { d->addFound(); }), this,
                              nullptr, 0);
        gtk_grid_attach(grid, scrolled(results, 100), 1, 4, 2, 1);
        Widget *add = button("Add selected result", [](Widget *, Dialog *d) { d->addFound(); });
        gtk_widget_set_halign(add, ALIGN_START);
        gtk_grid_attach(grid, add, 1, 5, 1, 1);

        cycle = gtk_combo_box_text_new();
        const auto &cycles = cycleOptions();
        for (size_t i = 0; i < cycles.size(); i++) gtk_combo_box_text_append_text(cycle, cycles[i].second.c_str());
        for (size_t i = 0; i < cycles.size(); i++)
            if (cycles[i].first == cfg.cycleSecs) gtk_combo_box_set_active(cycle, (int)i);
        gtk_widget_set_halign(cycle, ALIGN_START);
        gtk_grid_attach(grid, label("Cycle every"), 0, 6, 1, 1);
        gtk_grid_attach(grid, cycle, 1, 6, 1, 1);

        Widget *units = gtk_box_new(HORIZONTAL, 14);
        celsius = gtk_radio_button_new_with_label_from_widget(nullptr, "Celsius");
        fahrenheit = gtk_radio_button_new_with_label_from_widget(celsius, "Fahrenheit");
        gtk_toggle_button_set_active(cfg.units == "F" ? fahrenheit : celsius, 1);
        gtk_box_pack_start(units, celsius, 0, 0, 0);
        gtk_box_pack_start(units, fahrenheit, 0, 0, 0);
        gtk_grid_attach(grid, label("Units"), 0, 7, 1, 1);
        gtk_grid_attach(grid, units, 1, 7, 1, 1);

        Widget *version = label("Version " VER_STR);
        gtk_widget_set_valign(version, ALIGN_END);
        gtk_style_context_add_class(gtk_widget_get_style_context(version), "dim-label");
        gtk_grid_attach(grid, version, 0, 8, 1, 1);
        Widget *actions = gtk_box_new(HORIZONTAL, 8);
        gtk_widget_set_halign(actions, ALIGN_END);
        gtk_box_pack_start(actions, button("Save", [](Widget *, Dialog *d) { d->save(); }), 0, 0, 0);
        gtk_box_pack_start(actions, button("Cancel", [](Widget *, Dialog *d) { gtk_widget_destroy(d->window); }), 0, 0, 0);
        gtk_grid_attach(grid, actions, 1, 8, 2, 1);

        gtk_widget_show_all(window);
        refresh();
        gtk_widget_grab_focus(query);
    }

#ifdef WEATHER_TEST
    // Offscreen test: search, add a result, pick Open-Meteo, take a picture, save.
    void selfTest(const std::string &png) {
        auto settle = [] { for (int i = 0; i < 400; i++) { while (gtk_events_pending()) gtk_main_iteration(); } };
        gtk_toggle_button_set_active(source[2], 1);
        gtk_entry_set_text(query, "Brighton");
        search();
        addFound();
        settle();
        void *pix = gtk_offscreen_window_get_pixbuf(window);
        printf("results %d, active %d, snapshot %s\n", (int)found.size(), (int)cfg.active.size(),
               pix && gdk_pixbuf_save(pix, png.c_str(), "png", nullptr, nullptr) ? "saved" : "failed");
        save();
    }
#endif
};

}  // namespace

int showConfigureDialog() {
    if (!lockInstance("lcdweather-configure")) {
        fputs("the Configure dialog is already open\n", stderr);
        return 0;
    }
    if (!loadGtk() || !gtk_init_check(nullptr, nullptr)) {
        logWarn("cannot open the Configure dialog: GTK 3 and a graphical session are needed");
        fprintf(stderr, "lcdweather: cannot open a window (GTK 3 and a graphical session are needed).\n"
                        "Settings can also be edited in %s\n", configPath().c_str());
        return 1;
    }
    Dialog d;
    d.build();
#ifdef WEATHER_TEST
    if (!envString("WEATHER_SNAPSHOT").empty()) {
        d.selfTest(envString("WEATHER_SNAPSHOT"));
        return 0;
    }
#endif
    gtk_main();
    return 0;
}
