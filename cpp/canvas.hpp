// The 320x240 drawing surface (GDI+, part of Windows) and the weather icons.
#pragma once
#include "common.hpp"
#include <algorithm>
#include <memory>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include "providers.hpp"

constexpr int LCD_W = 320, LCD_H = 240;

struct Rgb { int r, g, b; };

enum class Face { Big, Mid, Small, Temp, MidBold };

// Starts GDI+ for the lifetime of the object.
struct GdiPlusSession {
    ULONG_PTR token = 0;
    GdiPlusSession() { Gdiplus::GdiplusStartupInput in; Gdiplus::GdiplusStartup(&token, &in, nullptr); }
    ~GdiPlusSession() { Gdiplus::GdiplusShutdown(token); }
};

class Canvas {
public:
    Canvas();
    void gradient(Rgb top, Rgb bottom);
    void text(float x, float y, const std::string &s, Face f, Rgb c);   // (x, y): top left of the line
    float width(const std::string &s, Face f);
    void box(float x0, float y0, float x1, float y1, float radius, Rgb c);
    void ellipse(float x0, float y0, float x1, float y1, Rgb c);
    void line(const std::vector<Gdiplus::PointF> &pts, float w, Rgb c);
    void polygon(const std::vector<Gdiplus::PointF> &pts, Rgb c);
    void icon(const Value &code, float x, float y, float s);           // BBC weatherType code
    void pixels(std::vector<BYTE> &bgra);                              // LCD_W * LCD_H * 4 bytes
    Gdiplus::Bitmap &bitmap() { return bmp; }

private:
    Gdiplus::Bitmap bmp;
    std::unique_ptr<Gdiplus::Graphics> g;
    std::unique_ptr<Gdiplus::Font> fonts[5];
    Gdiplus::StringFormat typographic;
    void cloud(float x, float y, float s, Rgb c);
};
