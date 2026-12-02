// The 320x240 drawing surface. Windows draws with GDI+ (canvas.cpp), Linux with its own small
// rasteriser (linux/canvas_linux.cpp); the weather icons (icons.cpp) are shared.
#pragma once
#include <memory>
#include <vector>
#include "common.hpp"
#include "providers.hpp"

constexpr int LCD_W = 320, LCD_H = 240;

struct Rgb { int r, g, b; };
struct Pt { float x, y; };

enum class Face { Big, Mid, Small, Temp, MidBold };

#ifdef _WIN32
// Starts GDI+ for the lifetime of the object.
struct GdiPlusSession {
    ULONG_PTR token = 0;
    GdiPlusSession();
    ~GdiPlusSession();
};
#endif

class Canvas {
public:
    Canvas();
    ~Canvas();
    void gradient(Rgb top, Rgb bottom);
    void text(float x, float y, const std::string &s, Face f, Rgb c);   // (x, y): top left of the line
    float width(const std::string &s, Face f);
    void box(float x0, float y0, float x1, float y1, float radius, Rgb c);
    void ellipse(float x0, float y0, float x1, float y1, Rgb c);
    void line(const std::vector<Pt> &pts, float w, Rgb c);
    void polygon(const std::vector<Pt> &pts, Rgb c);
    void icon(const Value &code, float x, float y, float s);           // BBC weatherType code
    void pixels(std::vector<BYTE> &bgra);                              // LCD_W * LCD_H * 4 bytes

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    void cloud(float x, float y, float s, Rgb c);
};
