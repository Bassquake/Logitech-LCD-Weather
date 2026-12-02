// Weather - weather applet for the SpacePilot Pro's 320x240 LCD on Linux, via 3DxLinux's LCD Manager.
//
//   lcdweather               run the applet
//   lcdweather --configure   show the Configure dialog (also the LCD Manager's Configure... button)
//   lcdweather --debug       log to the terminal too, including button presses
//
// Config: ~/.config/Weather/config.json    Log: ~/.local/state/Weather/weather.log
#include <atomic>
#include <climits>
#include <csignal>
#include <cstdio>
#include <unistd.h>
#include "app.hpp"
#include "lcd.hpp"
#include "platform_linux.hpp"
#include "version.h"

std::atomic<bool> g_quit{false};

namespace {
void onSignal(int) { g_quit = true; }

void openConfigure() {   // a separate process, so the LCD keeps updating while the dialog is open
    char exe[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    exe[n] = 0;
    const pid_t pid = fork();
    if (pid == 0) {
        signal(SIGCHLD, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        execl(exe, exe, "--configure", (char *)nullptr);
        _exit(127);
    }
    if (pid < 0) logWarn("could not open the configure dialog");
}

void run() {
    Lcd lcd("Weather");
    Canvas canvas;
    App app(loadConfig());
    logInfo("started, version " VER_STR);
    DWORD held = 0;
    int lastMinute = -1;
    unsigned long long seenConfig = fileTime(configPath());
    std::vector<BYTE> frame;
    bool pending = false;
    while (!g_quit) {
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
                logDebug(format("button 0x%04X", (unsigned)bit));
                app.key(bit);
            }
        app.tick();
        app.maybeRefresh();
        const int minute = localNow().minute;
        if (minute != lastMinute) {
            lastMinute = minute;
            app.invalidate();
        }
        if (app.takeDirty() || !lcd.opened()) {
            app.render(canvas);
            canvas.pixels(frame);
            pending = true;
        }
        if (pending && lcd.show(frame)) pending = false;
        usleep(lcd.opened() ? 50000 : 500000);
    }
}
}  // namespace

int main(int argc, char **argv) {
    bool configure = false;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--debug") g_debugLog = true;
        else if (a == "--configure") configure = true;
        else if (a == "--version") { puts("lcdweather " VER_STR); return 0; }
        else {
            puts("usage: lcdweather [--configure] [--debug] [--version]");
            return a == "--help" ? 0 : 2;
        }
    }
    initHttp();
    if (configure) return showConfigureDialog();
    if (!lockInstance("lcdweather")) {
        fputs("lcdweather is already running\n", stderr);
        return 0;
    }
    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);
    signal(SIGPIPE, SIG_IGN);   // the LCD Manager going away must not kill us
    signal(SIGCHLD, SIG_IGN);   // no zombies from the Configure dialog
    try {
        run();
    } catch (const std::exception &e) {
        logWarn(std::string("crashed: ") + e.what());
        return 1;
    }
    return 0;
}
