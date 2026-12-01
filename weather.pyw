r"""Weather - weather applet for the 320x240 LCD (SpacePilot Pro / G19) via
Logitech GamePanel LCD Manager.

Hello-world stage: placeholder main screen plus a settings screen to pick the
source (BBC Weather / Met Office), location and units.

Config: %APPDATA%\Weather\config.json
Log:    %LOCALAPPDATA%\Weather\weather.log   (--debug logs button codes)
"""
import ctypes
import json
import logging
import os
import sys
import threading
import time

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bbc  # noqa: E402
import icons  # noqa: E402
import metoffice  # noqa: E402
import lcd as L  # noqa: E402

APP = 'Weather'
LOG_DIR = os.path.join(os.environ.get('LOCALAPPDATA', '.'), APP)
CFG_DIR = os.path.join(os.environ.get('APPDATA', '.'), APP)
CFG_PATH = os.path.join(CFG_DIR, 'config.json')
log = logging.getLogger('weather')

W, H = L.WIDTH, L.HEIGHT
BG_TOP, BG_BOT = (28, 90, 160), (8, 24, 48)
FG, DIM = (245, 245, 245), (170, 190, 215)


def _font(name, size):
    try:
        return ImageFont.truetype(os.path.join(os.environ['WINDIR'], 'Fonts', name), size)
    except OSError:
        return ImageFont.load_default()


F_BIG, F_MID, F_SMALL = _font('segoeuib.ttf', 30), _font('segoeui.ttf', 16), _font('segoeui.ttf', 12)
F_TEMP, F_MIDB = _font('segoeuib.ttf', 58), _font('segoeuib.ttf', 16)
REFRESH_SECS = 15 * 60


def to_bgra(img):
    r, g, b = img.convert('RGB').split()
    return Image.merge('RGBA', (b, g, r, Image.new('L', img.size, 255))).tobytes()


PROVIDERS = [
    ('bbc', 'BBC Weather'),
    ('met', 'Met Office'),
]
# name, GeoNames id (BBC Weather uses these), latitude/longitude (Met Office)
DEFAULT_LOCATIONS = [
    {'name': 'London', 'geonames': 2643743, 'lat': 51.5074, 'lon': -0.1278},
    {'name': 'Birmingham', 'geonames': 2655603, 'lat': 52.4862, 'lon': -1.8904},
    {'name': 'Manchester', 'geonames': 2643123, 'lat': 53.4808, 'lon': -2.2426},
    {'name': 'Leeds', 'geonames': 2644688, 'lat': 53.8008, 'lon': -1.5491},
    {'name': 'Newcastle', 'geonames': 2641673, 'lat': 54.9783, 'lon': -1.6178},
    {'name': 'Bristol', 'geonames': 2654675, 'lat': 51.4545, 'lon': -2.5879},
    {'name': 'Cardiff', 'geonames': 2653822, 'lat': 51.4816, 'lon': -3.1791},
    {'name': 'Edinburgh', 'geonames': 2650225, 'lat': 55.9533, 'lon': -3.1883},
    {'name': 'Glasgow', 'geonames': 2648579, 'lat': 55.8642, 'lon': -4.2518},
    {'name': 'Belfast', 'geonames': 2655984, 'lat': 54.5973, 'lon': -5.9301},
]
DEFAULT_CONFIG = {
    'provider': 'bbc',
    'location': 'London',
    'units': 'C',
    'met_office_api_key': '',        # Met Office DataHub key, needed for the Met Office source
    'locations': DEFAULT_LOCATIONS,  # add your own entries here
}


def load_cfg():
    cfg = dict(DEFAULT_CONFIG)
    try:
        with open(CFG_PATH, encoding='utf-8') as f:
            cfg.update(json.load(f))
    except (OSError, ValueError):
        pass
    if not cfg.get('locations'):
        cfg['locations'] = DEFAULT_LOCATIONS
    return cfg


def save_cfg(cfg):
    try:
        os.makedirs(CFG_DIR, exist_ok=True)
        with open(CFG_PATH, 'w', encoding='utf-8') as f:
            json.dump(cfg, f, indent=2)
    except OSError:
        log.exception('saving config')


class App:
    """Screens: 'main' (placeholder weather page), 'settings', and 'picker' (a list of options)."""

    def __init__(self, cfg):
        self.cfg = cfg
        self.screen = 'main'
        self.picker = None      # (title, [(value, label)], on_pick)
        self.sel = 0
        self.dirty = True
        self.data = None          # normalised weather dict from a provider
        self.error = None
        self.fetching = False
        self.fetched_at = 0.0
        self.fetched_for = None   # (provider, location, units) the data belongs to

    def want(self):
        return (self.cfg['provider'], self.cfg['location'], self.cfg['units'])

    def refresh_secs(self):
        return 30 * 60 if self.cfg['provider'] == 'met' else REFRESH_SECS  # Met Office: 360 calls/day

    def maybe_refresh(self):
        """Start a background fetch if the data is stale or the settings changed."""
        if self.fetching:
            return
        stale = time.monotonic() - self.fetched_at > (self.refresh_secs() if self.data else 60)
        if self.fetched_for != self.want() or stale:
            self.fetching = True
            threading.Thread(target=self._fetch, args=(self.want(), self.location()), daemon=True).start()

    def _fetch(self, want, loc):
        provider, _, units = want
        try:
            if provider == 'bbc':
                data = bbc.fetch(loc['geonames'], units)
            else:
                data = metoffice.fetch(loc['lat'], loc['lon'], self.cfg.get('met_office_api_key', ''), units)
            self.data, self.error = data, None
            log.info('fetched %s %s: %s', provider, loc['name'], data['temp'])
        except metoffice.MissingKey:
            self.data, self.error = None, 'No Met Office API key'
            log.warning('Met Office selected but met_office_api_key is empty in %s', CFG_PATH)
        except Exception as e:
            log.warning('fetch failed: %s', e)
            self.error = 'Offline - ' + (str(e)[:40] or type(e).__name__)
        finally:
            if self.fetched_for != want:
                self.data = self.data if self.error is None else None
            self.fetched_for, self.fetched_at, self.fetching = want, time.monotonic(), False
            self.dirty = True

    def provider_label(self):
        return dict(PROVIDERS).get(self.cfg['provider'], self.cfg['provider'])

    def settings_rows(self):
        rows = [('Weather source', self.provider_label()),
                ('Location', self.cfg['location']),
                ('Units', '°' + self.cfg['units'])]
        if self.cfg['provider'] == 'met':
            rows.append(('Met Office API key', 'set' if self.cfg['met_office_api_key'] else 'not set'))
        rows.append(('Back', ''))
        return rows

    def open_picker(self, title, options, current, key):
        def on_pick(v):
            self.cfg[key] = v
        self.picker = (title, options, on_pick)
        self.sel = next((i for i, (v, _) in enumerate(options) if v == current), 0)
        self.screen = 'picker'

    def location(self):
        for loc in self.cfg['locations']:
            if loc['name'] == self.cfg['location']:
                return loc
        return self.cfg['locations'][0]

    # ---- input
    def activate(self):
        if self.screen == 'picker':
            self.picker[2](self.picker[1][self.sel][0])
            save_cfg(self.cfg)
            self.screen, self.sel = 'settings', 0
        elif self.screen == 'settings':
            label = self.settings_rows()[self.sel][0]
            if label == 'Weather source':
                self.open_picker('Weather source', PROVIDERS, self.cfg['provider'], 'provider')
            elif label == 'Location':
                opts = [(loc['name'], loc['name']) for loc in self.cfg['locations']]
                self.open_picker('Location', opts, self.cfg['location'], 'location')
            elif label == 'Units':
                self.open_picker('Units', [('C', 'Celsius (°C)'), ('F', 'Fahrenheit (°F)')],
                                 self.cfg['units'], 'units')
            elif label == 'Back':
                self.screen = 'main'
            # 'Met Office API key' is entered in config.json (no keyboard on the LCD)
        else:
            self.screen, self.sel = 'settings', 0
        self.dirty = True

    def back(self):
        self.screen = {'picker': 'settings', 'settings': 'main'}.get(self.screen, 'main')
        self.sel = 0
        self.dirty = True

    def key(self, bit):
        if bit == L.BTN_MENU:
            self.screen, self.sel = ('main', 0) if self.screen != 'main' else ('settings', 0)
        elif bit in (L.BTN_OK, L.BTN_RIGHT):
            self.activate()
        elif bit in (L.BTN_CANCEL, L.BTN_LEFT):
            self.back()
        elif bit in (L.BTN_UP, L.BTN_DOWN) and self.screen != 'main':
            n = len(self.picker[1]) if self.screen == 'picker' else len(self.settings_rows())
            self.sel = (self.sel + (1 if bit == L.BTN_DOWN else -1)) % n
        self.dirty = True

    # ---- drawing
    def render(self):
        img = Image.new('RGB', (W, H))
        d = ImageDraw.Draw(img)
        for y in range(H):  # vertical gradient
            t = y / (H - 1)
            d.line([(0, y), (W, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(BG_TOP, BG_BOT)))
        if self.screen == 'main':
            self.draw_main(d)
        else:
            self.draw_list(d)
        return to_bgra(img)

    def draw_main(self, d):
        u = '°' + self.cfg['units']
        d.text((14, 8), self.location()['name'], font=F_MIDB, fill=FG)
        clock = time.strftime('%H:%M')
        d.text((W - 14 - d.textlength(clock, font=F_MID), 8), clock, font=F_MID, fill=DIM)
        data = self.data if self.fetched_for == self.want() else None
        if not data:
            msg = self.error or ('Loading ' + self.provider_label() + '...')
            d.text((14, 100), msg, font=F_MID, fill=FG)
            if msg == 'No Met Office API key':
                d.text((14, 128), 'Add "met_office_api_key" to', font=F_SMALL, fill=DIM)
                d.text((14, 144), r'%APPDATA%\Weather\config.json,', font=F_SMALL, fill=DIM)
                d.text((14, 160), 'then restart the applet.', font=F_SMALL, fill=DIM)
            d.text((14, 212), 'OK or Menu: settings', font=F_SMALL, fill=DIM)
            return
        t = data['temp']
        d.text((12, 24), f"{t}{u}" if t is not None else '--', font=F_TEMP, fill=FG)
        icons.draw(d, data['wtype'], 216, 28, 92)
        d.text((14, 92), data['cond'] or '', font=F_MIDB, fill=FG)
        feels = f"Feels like {data['feels']}{u}" if data['feels'] is not None else ''
        d.text((14, 114), feels, font=F_MID, fill=DIM)
        wind = f"{data['wind_dir'] or ''} {data['wind']} {data['wind_unit']}" if data['wind'] is not None else '-'
        rain = f"{data['precip']}%" if data['precip'] is not None else '-'
        hum = f"{data['humidity']}%" if data['humidity'] is not None else '-'
        d.text((14, 136), f"Wind {wind}    Humidity {hum}    Rain {rain}", font=F_SMALL, fill=DIM)
        # next four days
        days = data['days'][1:5]
        cw = (W - 16) // 4
        for i, day in enumerate(days):
            x = 8 + i * cw
            d.rounded_rectangle((x + 2, 156, x + cw - 2, 232), 8, fill=(20, 60, 110))
            name = time.strftime('%a', time.strptime(day['date'], '%Y-%m-%d'))
            d.text((x + cw / 2 - d.textlength(name, font=F_SMALL) / 2, 160), name, font=F_SMALL, fill=FG)
            icons.draw(d, day['wtype'], x + cw / 2 - 17, 176, 34)
            hi = f"{day['max']}°" if day['max'] is not None else '-'
            lo = f"{day['min']}°" if day['min'] is not None else '-'
            tx = f"{hi} {lo}"
            d.text((x + cw / 2 - d.textlength(tx, font=F_SMALL) / 2, 214), tx, font=F_SMALL, fill=DIM)

    def draw_list(self, d):
        if self.screen == 'picker':
            title, options = self.picker[0], [label for _, label in self.picker[1]]
            values = [''] * len(options)
        else:
            title = 'Settings'
            rows = self.settings_rows()
            options, values = [r[0] for r in rows], [r[1] for r in rows]
        d.text((14, 8), title, font=F_BIG, fill=FG)
        per = 7
        top = max(0, min(self.sel - per // 2, len(options) - per))
        for i in range(top, min(len(options), top + per)):
            y = 56 + (i - top) * 25
            if i == self.sel:
                d.rounded_rectangle((8, y - 2, W - 8, y + 22), 6, fill=(30, 130, 220))
            d.text((16, y), options[i], font=F_MID, fill=FG)
            if values[i]:
                x = W - 16 - d.textlength(values[i], font=F_MID)
                d.text((x, y), values[i], font=F_MID, fill=FG if i == self.sel else DIM)
        d.text((14, 224), 'OK select   Cancel back   Menu exit', font=F_SMALL, fill=DIM)


def single_instance():
    ctypes.windll.kernel32.CreateMutexW(None, False, 'Weather_SingleInstance')
    return ctypes.windll.kernel32.GetLastError() != 183  # ERROR_ALREADY_EXISTS


def main():
    os.makedirs(LOG_DIR, exist_ok=True)
    logging.basicConfig(filename=os.path.join(LOG_DIR, 'weather.log'), level=logging.INFO,
                        format='%(asctime)s %(levelname)s %(name)s: %(message)s')
    if '--debug' in sys.argv:
        logging.getLogger().setLevel(logging.DEBUG)
        logging.getLogger().addHandler(logging.StreamHandler())
    if not single_instance():
        return
    lcd = L.Lcd(APP)
    app = App(load_cfg())
    log.info('started')
    held, last_min = 0, ''
    try:
        while True:
            note = lcd.notification()
            if note == L.NOTIFY_TERMINATE:
                log.info('LCD Manager asked us to quit')
                break
            if note == L.NOTIFY_CLOSE_CONNECTION:
                log.info('connection closed, reconnecting')
                lcd.reconnect()
                app.dirty = True
                continue
            b = lcd.buttons()
            pressed, held = b & ~held, b
            for bit, name in L.BTN_NAMES.items():
                if pressed & bit:
                    log.debug('button %s', name)
                    app.key(bit)
            app.maybe_refresh()
            minute = time.strftime('%H:%M')
            if minute != last_min:
                last_min, app.dirty = minute, True
            if app.dirty or not lcd.opened:
                if lcd.show(app.render()):
                    app.dirty = False
            time.sleep(0.05)
    except KeyboardInterrupt:
        pass
    except Exception:
        log.exception('crashed')
        raise
    finally:
        lcd.close()


if __name__ == '__main__':
    main()
