"""Draws simple weather icons from a BBC weatherType code with PIL (no image files needed).

BBC codes: 0 clear night, 1 sunny, 2/3 partly cloudy, 5 mist, 6 fog, 7 light cloud, 8 thick cloud,
9-15 rain/showers, 16-18 sleet, 19-21 hail, 22-27 snow, 28-30 thunder.
"""
CLOUD = (232, 238, 247)
CLOUD_DARK = (150, 160, 178)
SUN = (255, 205, 60)
MOON = (240, 240, 210)
RAIN = (90, 170, 255)
SNOW = (255, 255, 255)
BOLT = (255, 220, 60)

NIGHT = {0, 2, 9, 13, 16, 19, 22, 25, 28}


def kind(code):
    if code in (0, 1):
        return 'clear'
    if code in (2, 3):
        return 'partly'
    if code in (5, 6):
        return 'fog'
    if code == 7:
        return 'cloud'
    if code == 8:
        return 'overcast'
    if code in (11, 12, 9, 10):
        return 'lightrain'
    if code in (13, 14, 15):
        return 'rain'
    if code in (16, 17, 18, 19, 20, 21):
        return 'sleet'
    if code in (22, 23, 24, 25, 26, 27):
        return 'snow'
    if code in (28, 29, 30):
        return 'thunder'
    return 'cloud'


def _cloud(d, x, y, s, color):
    """Cloud occupying roughly (x, y) .. (x+s, y+0.6s)."""
    d.ellipse((x + .05 * s, y + .22 * s, x + .45 * s, y + .62 * s), fill=color)
    d.ellipse((x + .25 * s, y + .02 * s, x + .70 * s, y + .50 * s), fill=color)
    d.ellipse((x + .55 * s, y + .22 * s, x + .95 * s, y + .62 * s), fill=color)
    d.rounded_rectangle((x + .15 * s, y + .32 * s, x + .85 * s, y + .62 * s), int(.14 * s), fill=color)


def _sun(d, x, y, r, night):
    if night:
        d.ellipse((x - r, y - r, x + r, y + r), fill=MOON)
    else:
        d.ellipse((x - r, y - r, x + r, y + r), fill=SUN)


def draw(d, code, x, y, s):
    """Draw the icon for `code` into the square (x, y, x+s, y+s)."""
    k, night = kind(code), code in NIGHT
    if k == 'clear':
        _sun(d, x + s / 2, y + s / 2, s * .28, night)
        return
    if k == 'partly':
        _sun(d, x + s * .35, y + s * .35, s * .24, night)
        _cloud(d, x + s * .1, y + s * .3, s * .85, CLOUD)
        return
    if k == 'fog':
        for i in range(4):
            yy = y + s * (.25 + i * .16)
            d.rounded_rectangle((x + s * (.12 + .06 * (i % 2)), yy, x + s * (.88 - .06 * (i % 2)), yy + s * .07),
                                int(s * .03), fill=CLOUD_DARK)
        return
    if k in ('cloud', 'overcast'):
        if k == 'cloud':
            _cloud(d, x + s * .02, y + s * .25, s * .9, CLOUD)
        else:
            _cloud(d, x + s * .22, y + s * .12, s * .7, CLOUD_DARK)
            _cloud(d, x + s * .02, y + s * .28, s * .86, CLOUD)
        return
    _cloud(d, x + s * .05, y + s * .08, s * .9, CLOUD if k != 'thunder' else CLOUD_DARK)
    base = y + s * .66
    if k in ('lightrain', 'rain', 'sleet'):
        n = 3 if k == 'lightrain' else 4
        for i in range(n):
            px = x + s * (.25 + i * (.5 / (n - 1)))
            col = RAIN if k != 'sleet' or i % 2 == 0 else SNOW
            d.line((px, base, px - s * .07, base + s * .2), fill=col, width=max(2, int(s * .05)))
    elif k == 'snow':
        for i in range(4):
            px, py = x + s * (.22 + i * .19), base + s * (.04 + .1 * (i % 2))
            d.ellipse((px - s * .04, py, px + s * .04, py + s * .08), fill=SNOW)
    elif k == 'thunder':
        d.polygon([(x + s * .55, base - s * .06), (x + s * .38, base + s * .12), (x + s * .5, base + s * .12),
                   (x + s * .42, base + s * .3), (x + s * .66, base + s * .06), (x + s * .53, base + s * .06)],
                  fill=BOLT)
