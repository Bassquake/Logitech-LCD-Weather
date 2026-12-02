// Configure dialog: weather source, places to show (searched worldwide with Open-Meteo's geocoder,
// whose ids are the GeoNames ids BBC Weather uses), cycle time, units and Met Office API key.
// Saves config.json; the running applet notices and reloads.
#include "configure.hpp"
#include <commctrl.h>
#include <algorithm>
#include "resource.h"
#include "version.h"

namespace {

struct Found { std::string name, label, region; long long id; double lat, lon; };

struct Dialog {
    Config cfg;
    std::vector<Found> found;
    HWND hwnd = nullptr;

    HWND item(int id) const { return GetDlgItem(hwnd, id); }

    std::wstring textOf(int id) const {
        int n = GetWindowTextLengthW(item(id));
        std::wstring s(n + 1, 0);
        s.resize(GetWindowTextW(item(id), &s[0], n + 1));
        return s;
    }

    static std::string trimmed(const std::wstring &w) {
        size_t a = w.find_first_not_of(L" \t\r\n"), b = w.find_last_not_of(L" \t\r\n");
        return a == std::wstring::npos ? "" : narrow(w.substr(a, b - a + 1));
    }

    void message(const std::string &text, UINT flags = MB_ICONINFORMATION) {
        MessageBoxW(hwnd, widen(text).c_str(), L"Weather", flags);
    }

    void addString(int id, UINT msg, const std::string &s) {
        SendMessageW(item(id), msg, 0, (LPARAM)widen(s).c_str());
    }

    int selected(int id) const { return (int)SendMessageW(item(id), LB_GETCURSEL, 0, 0); }

    std::vector<std::string> spare() const {
        std::vector<std::string> s;
        for (const auto &l : cfg.locations)
            if (!cfg.isActive(l.name)) s.push_back(l.name);
        return s;
    }

    void updateState() {
        const BOOL met = IsDlgButtonChecked(hwnd, IDC_SRC_MET) == BST_CHECKED;
        EnableWindow(item(IDC_KEY), met);
        EnableWindow(item(IDC_CYCLE), cfg.active.size() > 1);
    }

    void refresh(const std::string &select = "") {
        SendMessageW(item(IDC_PLACES), LB_RESETCONTENT, 0, 0);
        int sel = 0;
        for (size_t i = 0; i < cfg.active.size(); i++) {
            addString(IDC_PLACES, LB_ADDSTRING, cfg.active[i]);
            if (cfg.active[i] == select) sel = (int)i;
        }
        SendMessageW(item(IDC_PLACES), LB_SETCURSEL, sel, 0);
        SendMessageW(item(IDC_SAVED), CB_RESETCONTENT, 0, 0);
        for (const auto &n : spare()) addString(IDC_SAVED, CB_ADDSTRING, n);
        SendMessageW(item(IDC_SAVED), CB_SETCURSEL, 0, 0);
        updateState();
    }

    void init() {
        HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP));
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
        CheckRadioButton(hwnd, IDC_SRC_BBC, IDC_SRC_OPEN, IDC_SRC_BBC);   // clears all three
        const int source = cfg.provider == "met" ? IDC_SRC_MET : cfg.provider == "open" ? IDC_SRC_OPEN : IDC_SRC_BBC;
        for (int id : {IDC_SRC_BBC, IDC_SRC_MET, IDC_SRC_OPEN})
            CheckDlgButton(hwnd, id, id == source ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemTextW(hwnd, IDC_KEY, widen(cfg.metKey).c_str());
        CheckRadioButton(hwnd, IDC_CELSIUS, IDC_FAHRENHEIT, cfg.units == "F" ? IDC_FAHRENHEIT : IDC_CELSIUS);
        const auto &cycles = cycleOptions();
        for (size_t i = 0; i < cycles.size(); i++) {
            addString(IDC_CYCLE, CB_ADDSTRING, cycles[i].second);
            if (cycles[i].first == cfg.cycleSecs) SendMessageW(item(IDC_CYCLE), CB_SETCURSEL, i, 0);
        }
        SetDlgItemTextA(hwnd, IDC_VERSION, "Version " VER_STR);
        refresh();
        SetForegroundWindow(hwnd);
        SetFocus(item(IDC_QUERY));
    }

    void move(int delta) {
        const int i = selected(IDC_PLACES), j = i + delta;
        if (i < 0 || j < 0 || j >= (int)cfg.active.size()) return;
        std::swap(cfg.active[i], cfg.active[j]);
        refresh(cfg.active[j]);
    }

    void remove() {
        const int i = selected(IDC_PLACES);
        if (i < 0) return;
        if (cfg.active.size() == 1) {
            message("At least one place is needed.");
            return;
        }
        cfg.active.erase(cfg.active.begin() + i);
        refresh();
    }

    void addSaved() {
        const int i = (int)SendMessageW(item(IDC_SAVED), CB_GETCURSEL, 0, 0);
        const auto names = spare();
        if (i < 0 || i >= (int)names.size()) return;
        cfg.active.push_back(names[i]);
        refresh(names[i]);
    }

    void search() {
        const std::string text = trimmed(textOf(IDC_QUERY));
        if (text.empty()) return;
        HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        HttpResponse r = httpsGet("https://geocoding-api.open-meteo.com/v1/search?name=" + urlEncode(text) +
                                  "&count=10&language=en&format=json");
        SetCursor(old);
        Json doc;
        if (!r.ok() || !Json::parse(r.body, doc)) {
            message("Place search failed:\n" + (r.error.empty() ? "unreadable response" : r.error), MB_ICONERROR);
            return;
        }
        found.clear();
        SendMessageW(item(IDC_RESULTS), LB_RESETCONTENT, 0, 0);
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
            if (f.name.empty()) continue;
            addString(IDC_RESULTS, LB_ADDSTRING, f.label);
            found.push_back(f);
        }
        if (found.empty()) addString(IDC_RESULTS, LB_ADDSTRING, "(no places found)");
        else SendMessageW(item(IDC_RESULTS), LB_SETCURSEL, 0, 0);
    }

    void addFound() {
        const int i = selected(IDC_RESULTS);
        if (i < 0 || i >= (int)found.size()) return;
        const Found &f = found[i];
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
        refresh(name);
    }

    void save() {
        const bool met = IsDlgButtonChecked(hwnd, IDC_SRC_MET) == BST_CHECKED;
        const std::string key = trimmed(textOf(IDC_KEY));
        if (met && key.empty() &&
            MessageBoxW(hwnd, L"Met Office needs an API key and none is entered.\nSave anyway?", L"Weather",
                        MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        cfg.provider = met ? "met" : IsDlgButtonChecked(hwnd, IDC_SRC_OPEN) == BST_CHECKED ? "open" : "bbc";
        cfg.metKey = key;
        cfg.units = IsDlgButtonChecked(hwnd, IDC_FAHRENHEIT) == BST_CHECKED ? "F" : "C";
        const int c = (int)SendMessageW(item(IDC_CYCLE), CB_GETCURSEL, 0, 0);
        if (c >= 0 && c < (int)cycleOptions().size()) cfg.cycleSecs = cycleOptions()[c].first;
        if (!cfg.isActive(cfg.location)) cfg.location = cfg.active.front();
        saveConfig(cfg);
        EndDialog(hwnd, IDOK);
    }

    void command(int id, int code) {
        switch (id) {
        case IDC_SRC_BBC: case IDC_SRC_MET: case IDC_SRC_OPEN:
            for (int other : {IDC_SRC_BBC, IDC_SRC_MET, IDC_SRC_OPEN})   // the key box splits the radio group
                CheckDlgButton(hwnd, other, other == id ? BST_CHECKED : BST_UNCHECKED);
            updateState();
            break;
        case IDC_UP: move(-1); break;
        case IDC_DOWN: move(1); break;
        case IDC_REMOVE: remove(); break;
        case IDC_ADD_SAVED: addSaved(); break;
        case IDC_SEARCH: search(); break;
        case IDC_ADD_FOUND: addFound(); break;
        case IDC_RESULTS: if (code == LBN_DBLCLK) addFound(); break;
        case IDOK:   // Enter in the search box searches instead of saving
            if (GetFocus() == item(IDC_QUERY)) search();
            else save();
            break;
        case IDCANCEL: EndDialog(hwnd, IDCANCEL); break;
        }
    }
};

INT_PTR CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(hwnd, DWLP_USER, lp);
        Dialog *d = (Dialog *)lp;
        d->hwnd = hwnd;
        d->init();
        return FALSE;   // focus was set by init()
    }
    Dialog *d = (Dialog *)GetWindowLongPtrW(hwnd, DWLP_USER);
    if (d && msg == WM_COMMAND) {
        d->command(LOWORD(wp), HIWORD(wp));
        return TRUE;
    }
    if (msg == WM_CTLCOLORSTATIC && GetDlgCtrlID((HWND)lp) == IDC_VERSION) {
        SetTextColor((HDC)wp, GetSysColor(COLOR_GRAYTEXT));
        SetBkMode((HDC)wp, TRANSPARENT);
        return (INT_PTR)GetSysColorBrush(COLOR_3DFACE);
    }
    return FALSE;
}

}  // namespace

int showConfigureDialog(HINSTANCE instance) {
    CreateMutexW(nullptr, FALSE, L"Weather_ConfigDialog");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {   // already open: bring it forward
        if (HWND other = FindWindowW(L"#32770", L"Weather - Configure")) SetForegroundWindow(other);
        return 0;
    }
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    Dialog d;
    d.cfg = loadConfig();
    if (DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_CONFIGURE), nullptr, proc, (LPARAM)&d) == -1) {
        logWarn(format("could not create the configure dialog (error %lu)", GetLastError()));
        return 1;
    }
    return 0;
}
