// Linux implementation of Lcd, on 3DxLinux's lglcd-compatible library (third_party/), which talks to
// 3dxlinux-lcdmgr.
#include "lcd.hpp"
#include <atomic>
#include <cstring>
#include <unistd.h>
#include "canvas.hpp"
#include "3dxlinuxlcd.h"

extern std::atomic<bool> g_quit;

namespace {
int g_connection = LGLCD_INVALID_CONNECTION;
int g_device = LGLCD_INVALID_DEVICE;
std::atomic<DWORD> g_held{0}, g_pressed{0}, g_notify{0};
std::atomic<bool> g_configure{false};
lgLcdBitmap g_bitmap;

// Callbacks run on the library's reader thread. Presses are latched so a quick tap isn't missed.
DWORD onButtons(int, DWORD buttons, const PVOID) {
    g_pressed |= buttons & ~g_held.exchange(buttons);
    return 0;
}
DWORD onNotify(int, const PVOID, DWORD code, DWORD, DWORD, DWORD, DWORD) { g_notify = code; return 0; }
DWORD onConfigure(int, const PVOID) { g_configure = true; return 0; }

// The program-list icon on the LCD: sun behind a cloud on a rounded blue square.
void setIcon(int connection) {
    constexpr int N = 32;
    const Rgb key{255, 0, 255};
    Canvas c;
    c.gradient(key, key);
    c.box(0, 0, N, N, 7, {28, 90, 160});
    c.icon(2 + 1, 2, 2, N - 4);   // 3: partly cloudy (day)
    std::vector<BYTE> bgra, rgba((size_t)N * N * 4, 0);
    c.pixels(bgra);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const BYTE *s = &bgra[((size_t)y * LCD_W + x) * 4];
            BYTE *d = &rgba[((size_t)y * N + x) * 4];
            const bool outside = s[2] > 140 && s[0] > 200 && s[1] < 70;   // key colour (and its soft edge)
            d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = outside ? 0 : 255;
        }
    tdxLcdSetIcon(connection, N, N, rgba.data());
}
}  // namespace

Lcd::Lcd(const std::string &friendlyName) : name(friendlyName) { connect(); }
Lcd::~Lcd() { close(); }

void Lcd::connect() {
    bool logged = false;
    while (!g_quit) {
        lgLcdInit();
        lgLcdConnectContextEx ctx;
        memset(&ctx, 0, sizeof ctx);
        ctx.appFriendlyName = name.c_str();
        ctx.isPersistent = 1;       // stays listed in the LCD Manager when not running
        ctx.isAutostartable = 1;
        ctx.connection = LGLCD_INVALID_CONNECTION;
        ctx.dwAppletCapabilitiesSupported = LGLCD_APPLET_CAP_QVGA;
        ctx.onNotify.notificationCallback = onNotify;
        ctx.onConfigure.configCallback = onConfigure;
        g_notify = 0;
        const DWORD rc = lgLcdConnectEx(&ctx);
        if (rc == 0) {
            g_connection = ctx.connection;
            setIcon(g_connection);
            return;
        }
        if (!logged) logInfo(format("waiting for 3dxlinux-lcdmgr (connect error %u)", (unsigned)rc));
        logged = true;
        close();
        for (int i = 0; i < 30 && !g_quit; i++) usleep(100000);
    }
}

void Lcd::close() {
    if (g_device != LGLCD_INVALID_DEVICE) lgLcdClose(g_device);
    if (g_connection != LGLCD_INVALID_CONNECTION) lgLcdDisconnect(g_connection);
    g_device = LGLCD_INVALID_DEVICE;
    g_connection = LGLCD_INVALID_CONNECTION;
    lgLcdDeInit();
    g_held = g_pressed = 0;
    g_notify = 0;   // disconnecting reports "connection closed" itself
}

void Lcd::reconnect() {
    close();
    sleep(2);
    connect();
}

bool Lcd::opened() const { return g_device != LGLCD_INVALID_DEVICE; }

bool Lcd::show(const std::vector<BYTE> &bgra) {
    if (g_connection == LGLCD_INVALID_CONNECTION) return false;
    if (g_device == LGLCD_INVALID_DEVICE) {
        lgLcdOpenByTypeContext ctx;
        memset(&ctx, 0, sizeof ctx);
        ctx.connection = g_connection;
        ctx.deviceType = LGLCD_DEVICE_QVGA;
        ctx.onSoftbuttonsChanged.softbuttonsChangedCallback = onButtons;
        ctx.device = LGLCD_INVALID_DEVICE;
        if (lgLcdOpenByType(&ctx) != 0) return false;   // no device attached (yet)
        g_device = ctx.device;
    }
    g_bitmap.hdr.Format = LGLCD_BMP_FORMAT_QVGAx32;
    if (bgra.size() != sizeof g_bitmap.bmp_qvga32.pixels) return false;
    memcpy(g_bitmap.bmp_qvga32.pixels, bgra.data(), bgra.size());
    const DWORD rc = lgLcdUpdateBitmap(g_device, &g_bitmap.hdr, LGLCD_ASYNC_UPDATE(LGLCD_PRIORITY_NORMAL));
    if (rc != 0) {
        lgLcdClose(g_device);
        g_device = LGLCD_INVALID_DEVICE;
    }
    return rc == 0;
}

DWORD Lcd::buttons() { return g_held.load() | g_pressed.exchange(0); }
DWORD Lcd::takeNotification() { return g_notify.exchange(0); }
bool Lcd::takeConfigure() { return g_configure.exchange(false); }
