// Linux implementation of Canvas: a small anti-aliased rasteriser, so no graphics libraries are needed.
#include "canvas.hpp"
#include <algorithm>
#include <cmath>
#include "font_data.hpp"

namespace {
constexpr float PI = 3.14159265f;
constexpr int SUB = 4;   // vertical samples per pixel

// Next code point of a UTF-8 string (bad bytes become '?').
unsigned nextChar(const std::string &s, size_t &i) {
    const unsigned char c = s[i++];
    if (c < 0x80) return c;
    const int more = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (more < 0) return '?';
    unsigned cp = c & (0x3F >> more);
    for (int k = 0; k < more; k++) {
        if (i >= s.size() || ((unsigned char)s[i] & 0xC0) != 0x80) return '?';
        cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
    }
    return cp;
}

const Glyph *findGlyph(const BitmapFont &f, unsigned cp) {
    const Glyph *end = f.glyphs + f.count;
    const Glyph *g = std::lower_bound(f.glyphs, end, cp, [](const Glyph &a, unsigned v) { return a.cp < v; });
    if (g != end && g->cp == cp) return g;
    return cp == '?' ? nullptr : findGlyph(f, '?');
}
}  // namespace

struct Canvas::Impl {
    std::vector<uint32_t> px = std::vector<uint32_t>((size_t)LCD_W * LCD_H, 0xFF000000u);   // 0xAARRGGBB

    void blend(int x, int y, Rgb c, int a) {
        if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H || a <= 0) return;
        uint32_t &p = px[(size_t)y * LCD_W + x];
        auto mix = [a](int to, int from) { return (to * a + from * (255 - a) + 127) / 255; };
        p = 0xFF000000u | (mix(c.r, (p >> 16) & 255) << 16) | (mix(c.g, (p >> 8) & 255) << 8) | mix(c.b, p & 255);
    }

    // Fills a polygon (even-odd rule) with coverage-based anti-aliasing.
    void fill(const std::vector<Pt> &pts, Rgb c) {
        if (pts.size() < 3) return;
        float top = pts[0].y, bottom = pts[0].y;
        for (const auto &p : pts) { top = std::min(top, p.y); bottom = std::max(bottom, p.y); }
        std::vector<float> cover(LCD_W), cross;
        for (int y = std::max(0, (int)std::floor(top)); y < std::min(LCD_H, (int)std::ceil(bottom)); y++) {
            std::fill(cover.begin(), cover.end(), 0.0f);
            for (int s = 0; s < SUB; s++) {
                const float sy = y + (s + 0.5f) / SUB;
                cross.clear();
                for (size_t i = 0, j = pts.size() - 1; i < pts.size(); j = i++) {
                    const Pt &a = pts[j], &b = pts[i];
                    if ((a.y <= sy) != (b.y <= sy)) cross.push_back(a.x + (sy - a.y) / (b.y - a.y) * (b.x - a.x));
                }
                std::sort(cross.begin(), cross.end());
                for (size_t i = 0; i + 1 < cross.size(); i += 2) {
                    const float x0 = std::max(0.0f, cross[i]), x1 = std::min((float)LCD_W, cross[i + 1]);
                    for (int x = (int)x0; x < x1; x++)
                        cover[x] += (std::min(x1, x + 1.0f) - std::max(x0, (float)x)) / SUB;
                }
            }
            for (int x = 0; x < LCD_W; x++)
                if (cover[x] > 0) blend(x, y, c, (int)(std::min(1.0f, cover[x]) * 255 + 0.5f));
        }
    }
};

Canvas::Canvas() : impl(new Impl) {}
Canvas::~Canvas() = default;

void Canvas::gradient(Rgb a, Rgb b) {
    for (int y = 0; y < LCD_H; y++) {
        const float t = (float)y / (LCD_H - 1);
        const uint32_t p = 0xFF000000u | ((int)(a.r + (b.r - a.r) * t) << 16) | ((int)(a.g + (b.g - a.g) * t) << 8) |
                           (int)(a.b + (b.b - a.b) * t);
        std::fill_n(impl->px.begin() + (size_t)y * LCD_W, LCD_W, p);
    }
}

void Canvas::text(float x, float y, const std::string &s, Face f, Rgb c) {
    const BitmapFont &font = FONTS[(int)f];
    float pen = (float)(int)x;
    const int top = (int)y;
    for (size_t i = 0; i < s.size();) {
        const Glyph *g = findGlyph(font, nextChar(s, i));
        if (!g) continue;
        const uint8_t *alpha = font.alpha + g->offset;
        const int left = (int)std::lround(pen) + g->x;
        for (int row = 0; row < g->h; row++)
            for (int col = 0; col < g->w; col++) impl->blend(left + col, top + g->y + row, c, alpha[row * g->w + col]);
        pen += g->advance / 64.0f;
    }
}

float Canvas::width(const std::string &s, Face f) {
    float w = 0;
    for (size_t i = 0; i < s.size();)
        if (const Glyph *g = findGlyph(FONTS[(int)f], nextChar(s, i))) w += g->advance / 64.0f;
    return w;
}

void Canvas::box(float x0, float y0, float x1, float y1, float radius, Rgb c) {
    const float r = std::max(0.0f, std::min(radius, std::min(x1 - x0, y1 - y0) / 2));
    const Pt centres[4] = {{x0 + r, y0 + r}, {x1 - r, y0 + r}, {x1 - r, y1 - r}, {x0 + r, y1 - r}};
    std::vector<Pt> pts;
    for (int corner = 0; corner < 4; corner++)
        for (int i = 0; i <= 8; i++) {
            const float a = PI + corner * PI / 2 + i * PI / 16;
            pts.push_back({centres[corner].x + r * std::cos(a), centres[corner].y + r * std::sin(a)});
        }
    impl->fill(pts, c);
}

void Canvas::ellipse(float x0, float y0, float x1, float y1, Rgb c) {
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
    std::vector<Pt> pts;
    for (int i = 0; i < 48; i++)
        pts.push_back({cx + rx * std::cos(i * PI / 24), cy + ry * std::sin(i * PI / 24)});
    impl->fill(pts, c);
}

void Canvas::line(const std::vector<Pt> &pts, float w, Rgb c) {
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        const Pt &a = pts[i], &b = pts[i + 1];
        const float len = std::hypot(b.x - a.x, b.y - a.y);
        if (len <= 0) continue;
        const float nx = -(b.y - a.y) / len * w / 2, ny = (b.x - a.x) / len * w / 2;
        impl->fill({{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}}, c);
        if (i) ellipse(a.x - w / 2, a.y - w / 2, a.x + w / 2, a.y + w / 2, c);   // round the joint
    }
}

void Canvas::polygon(const std::vector<Pt> &pts, Rgb c) { impl->fill(pts, c); }

void Canvas::pixels(std::vector<BYTE> &out) {
    out.resize((size_t)LCD_W * LCD_H * 4);
    for (size_t i = 0; i < impl->px.size(); i++) {
        const uint32_t p = impl->px[i];
        out[i * 4] = p & 255;
        out[i * 4 + 1] = (p >> 8) & 255;
        out[i * 4 + 2] = (p >> 16) & 255;
        out[i * 4 + 3] = 255;
    }
}
