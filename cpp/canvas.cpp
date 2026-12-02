#include "canvas.hpp"
#include <algorithm>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>

using namespace Gdiplus;

namespace {
Color color(Rgb c) { return Color(255, (BYTE)c.r, (BYTE)c.g, (BYTE)c.b); }
std::vector<PointF> points(const std::vector<Pt> &pts) {
    std::vector<PointF> out;
    for (const auto &p : pts) out.emplace_back(p.x, p.y);
    return out;
}
}

GdiPlusSession::GdiPlusSession() { GdiplusStartupInput in; GdiplusStartup(&token, &in, nullptr); }
GdiPlusSession::~GdiPlusSession() { GdiplusShutdown(token); }

struct Canvas::Impl {
    Bitmap bmp{LCD_W, LCD_H, PixelFormat32bppARGB};
    std::unique_ptr<Graphics> g;
    std::unique_ptr<Font> fonts[5];
    StringFormat typographic{StringFormat::GenericTypographic()};
};

Canvas::Canvas() : impl(new Impl) {
    auto &g = impl->g;
    auto &fonts = impl->fonts;
    auto &typographic = impl->typographic;
    g.reset(new Graphics(&impl->bmp));
    g->SetSmoothingMode(SmoothingModeAntiAlias);
    g->SetPixelOffsetMode(PixelOffsetModeHalf);
    g->SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    typographic.SetFormatFlags(typographic.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces |
                               StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
    const struct { float size; bool bold; } spec[5] = {{30, true}, {16, false}, {12, false}, {58, true}, {16, true}};
    FontFamily segoe(L"Segoe UI");
    const FontFamily *family = segoe.IsAvailable() ? &segoe : FontFamily::GenericSansSerif();
    for (int i = 0; i < 5; i++)
        fonts[i].reset(new Font(family, spec[i].size, spec[i].bold ? FontStyleBold : FontStyleRegular, UnitPixel));
}

Canvas::~Canvas() = default;

void Canvas::gradient(Rgb a, Rgb b) {
    impl->g->SetSmoothingMode(SmoothingModeNone);
    for (int y = 0; y < LCD_H; y++) {
        float t = (float)y / (LCD_H - 1);
        SolidBrush brush(color({(int)(a.r + (b.r - a.r) * t), (int)(a.g + (b.g - a.g) * t),
                                (int)(a.b + (b.b - a.b) * t)}));
        impl->g->FillRectangle(&brush, 0, y, LCD_W, 1);
    }
    impl->g->SetSmoothingMode(SmoothingModeAntiAlias);
}

void Canvas::text(float x, float y, const std::string &s, Face f, Rgb c) {
    if (s.empty()) return;
    std::wstring w = widen(s);
    SolidBrush brush(color(c));
    impl->g->DrawString(w.c_str(), (int)w.size(), impl->fonts[(int)f].get(), PointF((float)(int)x, (float)(int)y),
                  &impl->typographic, &brush);
}

float Canvas::width(const std::string &s, Face f) {
    if (s.empty()) return 0;
    std::wstring w = widen(s);
    RectF r;
    impl->g->MeasureString(w.c_str(), (int)w.size(), impl->fonts[(int)f].get(), PointF(0, 0), &impl->typographic, &r);
    return r.Width;
}

void Canvas::box(float x0, float y0, float x1, float y1, float radius, Rgb c) {
    SolidBrush brush(color(c));
    float d = std::min(radius * 2, std::min(x1 - x0, y1 - y0));
    if (d <= 0) {
        impl->g->FillRectangle(&brush, x0, y0, x1 - x0, y1 - y0);
        return;
    }
    GraphicsPath p;
    p.AddArc(x0, y0, d, d, 180, 90);
    p.AddArc(x1 - d, y0, d, d, 270, 90);
    p.AddArc(x1 - d, y1 - d, d, d, 0, 90);
    p.AddArc(x0, y1 - d, d, d, 90, 90);
    p.CloseFigure();
    impl->g->FillPath(&brush, &p);
}

void Canvas::ellipse(float x0, float y0, float x1, float y1, Rgb c) {
    SolidBrush brush(color(c));
    impl->g->FillEllipse(&brush, x0, y0, x1 - x0, y1 - y0);
}

void Canvas::line(const std::vector<Pt> &pts, float w, Rgb c) {
    Pen pen(color(c), w);
    const auto p = points(pts);
    impl->g->DrawLines(&pen, p.data(), (int)p.size());
}

void Canvas::polygon(const std::vector<Pt> &pts, Rgb c) {
    SolidBrush brush(color(c));
    const auto p = points(pts);
    impl->g->FillPolygon(&brush, p.data(), (int)p.size());
}

void Canvas::pixels(std::vector<BYTE> &out) {
    out.resize(LCD_W * LCD_H * 4);
    impl->g->Flush(FlushIntentionSync);
    BitmapData data;
    Rect all(0, 0, LCD_W, LCD_H);
    if (impl->bmp.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &data) != Ok) return;
    for (int y = 0; y < LCD_H; y++)
        memcpy(&out[(size_t)y * LCD_W * 4], (const BYTE *)data.Scan0 + (ptrdiff_t)y * data.Stride, LCD_W * 4);
    impl->bmp.UnlockBits(&data);
}
