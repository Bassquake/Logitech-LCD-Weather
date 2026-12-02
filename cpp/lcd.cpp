#include "lcd.hpp"
#include <atomic>
#include "lglcd.h"

namespace {
int g_connection = LGLCD_INVALID_CONNECTION;
int g_device = LGLCD_INVALID_DEVICE;
std::atomic<DWORD> g_buttons{0}, g_notify{0};
std::atomic<bool> g_configure{false};
lgLcdBitmap g_bitmap;

DWORD WINAPI onButtons(int, DWORD buttons, const PVOID) { g_buttons = buttons; return 0; }
DWORD WINAPI onNotify(int, const PVOID, DWORD code, DWORD, DWORD, DWORD, DWORD) { g_notify = code; return 0; }
DWORD WINAPI onConfigure(int, const PVOID) { g_configure = true; return 0; }
}

Lcd::Lcd(const std::string &friendlyName) : name(widen(friendlyName)) { connect(); }
Lcd::~Lcd() { close(); }

void Lcd::connect() {
    for (;;) {
        DWORD rc = lgLcdInit();
        if (rc == ERROR_SUCCESS || rc == ERROR_ALREADY_INITIALIZED) {
            lgLcdConnectContextExW ctx;
            ZeroMemory(&ctx, sizeof ctx);
            ctx.appFriendlyName = name.c_str();   // LCD Manager may keep the pointer
            ctx.isPersistent = TRUE;         // stay listed in LCD Manager when not running
            ctx.isAutostartable = TRUE;
            ctx.connection = LGLCD_INVALID_CONNECTION;
            ctx.dwAppletCapabilitiesSupported = LGLCD_APPLET_CAP_QVGA;
            ctx.onNotify.notificationCallback = onNotify;
            ctx.onConfigure.configCallback = onConfigure;   // enables the Configure button
            rc = lgLcdConnectExW(&ctx);
            if (rc == ERROR_SUCCESS) {
                g_connection = ctx.connection;
                return;
            }
        }
        logInfo(format("connecting to LCD Manager failed (%lu), is it running? retrying", rc));
        close();
        Sleep(3000);
    }
}

void Lcd::close() {
    if (g_device != LGLCD_INVALID_DEVICE) lgLcdClose(g_device);
    if (g_connection != LGLCD_INVALID_CONNECTION) lgLcdDisconnect(g_connection);
    g_device = LGLCD_INVALID_DEVICE;
    g_connection = LGLCD_INVALID_CONNECTION;
    lgLcdDeInit();
}

void Lcd::reconnect() {
    close();
    Sleep(2000);   // give a restarting LCD Manager time to come up
    connect();
}

bool Lcd::opened() const { return g_device != LGLCD_INVALID_DEVICE; }

bool Lcd::show(const std::vector<BYTE> &bgra) {
    if (g_device == LGLCD_INVALID_DEVICE) {
        lgLcdOpenByTypeContext ctx;
        ZeroMemory(&ctx, sizeof ctx);
        ctx.connection = g_connection;
        ctx.deviceType = LGLCD_DEVICE_QVGA;
        ctx.onSoftbuttonsChanged.softbuttonsChangedCallback = onButtons;
        ctx.device = LGLCD_INVALID_DEVICE;
        if (lgLcdOpenByType(&ctx) != ERROR_SUCCESS) return false;   // no device attached (yet)
        g_device = ctx.device;
    }
    g_bitmap.hdr.Format = LGLCD_BMP_FORMAT_QVGAx32;
    if (bgra.size() != sizeof g_bitmap.bmp_qvga32.pixels) return false;
    CopyMemory(g_bitmap.bmp_qvga32.pixels, bgra.data(), bgra.size());
    DWORD rc = lgLcdUpdateBitmap(g_device, &g_bitmap.hdr, LGLCD_ASYNC_UPDATE(LGLCD_PRIORITY_NORMAL));
    if (rc != ERROR_SUCCESS) {
        lgLcdClose(g_device);
        g_device = LGLCD_INVALID_DEVICE;
    }
    return rc == ERROR_SUCCESS;
}

DWORD Lcd::buttons() { return g_buttons; }
DWORD Lcd::takeNotification() { return g_notify.exchange(0); }
bool Lcd::takeConfigure() { return g_configure.exchange(false); }
