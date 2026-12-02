// Logitech LCD SDK (lglcd.lib, linked statically) for the 320x240 colour device.
#pragma once
#include <vector>
#include "common.hpp"

enum { NOTE_NONE = 0, NOTE_CLOSE_CONNECTION = 3, NOTE_TERMINATE = 6 };   // LGLCD_NOTIFICATION_*

class Lcd {
public:
    explicit Lcd(const std::string &name);   // waits for LCD Manager if it isn't running yet
    ~Lcd();
    void reconnect();
    bool opened() const;
    bool show(const std::vector<BYTE> &bgra);
    DWORD buttons();             // current soft-button bitmask
    DWORD takeNotification();    // last notification code, then clears it
    bool takeConfigure();        // true once after LCD Manager's Configure button

private:
    const PathString name;
    void connect();
    void close();
};
