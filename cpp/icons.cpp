// Weather icons drawn from Canvas primitives (shared by Windows and Linux).
#include "canvas.hpp"
#include <algorithm>

namespace {
const Rgb CLOUD{232, 238, 247}, CLOUD_DARK{150, 160, 178}, SUN{255, 205, 60}, MOON{240, 240, 210},
    RAIN{90, 170, 255}, SNOW{255, 255, 255}, BOLT{255, 220, 60};
}

// Cloud occupying roughly (x, y) .. (x+s, y+0.6s).
void Canvas::cloud(float x, float y, float s, Rgb c) {
    ellipse(x + .05f * s, y + .22f * s, x + .45f * s, y + .62f * s, c);
    ellipse(x + .25f * s, y + .02f * s, x + .70f * s, y + .50f * s, c);
    ellipse(x + .55f * s, y + .22f * s, x + .95f * s, y + .62f * s, c);
    box(x + .15f * s, y + .32f * s, x + .85f * s, y + .62f * s, .14f * s, c);
}

// BBC codes: 0 clear night, 1 sunny, 2/3 partly cloudy, 5/6 mist/fog, 7 light cloud, 8 thick cloud,
// 9-15 rain/showers, 16-21 sleet/hail, 22-27 snow, 28-30 thunder. Unknown draws a cloud.
void Canvas::icon(const Value &value, float x, float y, float s) {
    const int code = value.value_or(-1);
    const bool night = code == 0 || code == 2 || code == 9 || code == 13 || code == 16 || code == 19 ||
                       code == 22 || code == 25 || code == 28;
    auto sun = [&](float cx, float cy, float r) { ellipse(cx - r, cy - r, cx + r, cy + r, night ? MOON : SUN); };

    if (code == 0 || code == 1) { sun(x + s / 2, y + s / 2, s * .28f); return; }
    if (code == 2 || code == 3) {
        sun(x + s * .35f, y + s * .35f, s * .24f);
        cloud(x + s * .1f, y + s * .3f, s * .85f, CLOUD);
        return;
    }
    if (code == 5 || code == 6) {
        for (int i = 0; i < 4; i++) {
            float yy = y + s * (.25f + i * .16f);
            box(x + s * (.12f + .06f * (i % 2)), yy, x + s * (.88f - .06f * (i % 2)), yy + s * .07f, s * .03f,
                CLOUD_DARK);
        }
        return;
    }
    if (code == 8) {
        cloud(x + s * .22f, y + s * .12f, s * .7f, CLOUD_DARK);
        cloud(x + s * .02f, y + s * .28f, s * .86f, CLOUD);
        return;
    }
    if (code < 9 || code > 30) { cloud(x + s * .02f, y + s * .25f, s * .9f, CLOUD); return; }

    const bool thunder = code >= 28;
    cloud(x + s * .05f, y + s * .08f, s * .9f, thunder ? CLOUD_DARK : CLOUD);
    const float base = y + s * .66f;
    if (thunder) {
        polygon({{x + s * .55f, base - s * .06f}, {x + s * .38f, base + s * .12f}, {x + s * .5f, base + s * .12f},
                 {x + s * .42f, base + s * .3f}, {x + s * .66f, base + s * .06f}, {x + s * .53f, base + s * .06f}},
                BOLT);
    } else if (code >= 22) {
        for (int i = 0; i < 4; i++) {
            float px = x + s * (.22f + i * .19f), py = base + s * (.04f + .1f * (i % 2));
            ellipse(px - s * .04f, py, px + s * .04f, py + s * .08f, SNOW);
        }
    } else {
        const bool light = code <= 12, sleet = code >= 16;
        const int n = light ? 3 : 4;
        for (int i = 0; i < n; i++) {
            float px = x + s * (.25f + i * (.5f / (n - 1)));
            line({{px, base}, {px - s * .07f, base + s * .2f}}, std::max(2.0f, (float)(int)(s * .05f)),
                 sleet && i % 2 ? SNOW : RAIN);
        }
    }
}
