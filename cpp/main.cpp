// Weather - weather applet for the 320x240 LCD (SpacePilot Pro / G19) via Logitech LCD Manager.
//
//   LCDWeather.exe               run the applet
//   LCDWeather.exe --configure   show the Configure dialog (also LCD Manager's Configure button)
//   LCDWeather.exe --debug       also log button presses
//
// Config: %APPDATA%\Weather\config.json    Log: %LOCALAPPDATA%\Weather\weather.log
#include "app.hpp"
#include "configure.hpp"
#include "lcd.hpp"
#include "version.h"

namespace {
void openConfigure() {   // a separate process, so the LCD keeps updating while the dialog is open
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --configure";
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe, &command[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        logWarn(format("could not open the configure dialog (error %lu)", GetLastError()));
        return;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

void run() {
    Lcd lcd(L"Weather");
    Canvas canvas;
    App app(loadConfig());
    logInfo("started, version " VER_STR);
    DWORD held = 0;
    int lastMinute = -1;
    unsigned long long seenConfig = fileTime(configPath());
    std::vector<BYTE> frame;
    bool pending = true;
    for (;;) {
        const DWORD note = lcd.takeNotification();
        if (note == NOTE_TERMINATE) {
            logInfo("LCD Manager asked us to quit");
            break;
        }
        if (note == NOTE_CLOSE_CONNECTION) {
            logInfo("connection closed, reconnecting");
            lcd.reconnect();
            app.invalidate();
            continue;
        }
        if (lcd.takeConfigure()) openConfigure();
        const unsigned long long changed = fileTime(configPath());
        if (changed != seenConfig) {   // saved by the Configure dialog (or by our own settings screens)
            seenConfig = changed;
            const Config next = loadConfig();
            if (!app.matches(next)) {
                app.reload(next);
                logInfo("config reloaded");
            }
        }
        const DWORD b = lcd.buttons(), pressed = b & ~held;
        held = b;
        for (DWORD bit = BTN_LEFT; bit <= BTN_MENU; bit <<= 1)
            if (pressed & bit) {
                logDebug(format("button 0x%04lX", bit));
                app.key(bit);
            }
        app.tick();
        app.maybeRefresh();
        SYSTEMTIME t;
        GetLocalTime(&t);
        if (t.wMinute != lastMinute) {
            lastMinute = t.wMinute;
            app.invalidate();
        }
        if (app.takeDirty() || !lcd.opened()) {
            app.render(canvas);
            canvas.pixels(frame);
            pending = true;
        }
        if (pending && lcd.show(frame)) pending = false;
        Sleep(lcd.opened() ? 50 : 500);
    }
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
    const std::wstring args = commandLine ? commandLine : L"";
    g_debugLog = args.find(L"--debug") != std::wstring::npos;
    if (args.find(L"--configure") != std::wstring::npos) return showConfigureDialog(instance);

    CreateMutexW(nullptr, FALSE, L"Weather_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    GdiPlusSession gdiplus;
    try {
        run();
    } catch (const std::exception &e) {
        logWarn(std::string("crashed: ") + e.what());
        return 1;
    }
    return 0;
}
