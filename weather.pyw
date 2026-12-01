r"""Weather - weather applet for the 320x240 LCD (SpacePilot Pro / G19) via
Logitech GamePanel LCD Manager.

Hello-world stage: placeholder main screen plus a settings screen to pick the
source (BBC Weather / Met Office), location and units.

Config: %APPDATA%\Weather\config.json
Log:    %LOCALAPPDATA%\Weather\weather.log   (--debug logs button codes)
"""
import ctypes
import logging
import os
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'lib'))  # Pillow installed beside the script (see install.cmd)
sys.path.insert(0, HERE)

from PIL import Image, ImageDraw, ImageFont  # noqa: E402

import bbc  # noqa: E402
import icons  # noqa: E402
import metoffice  # noqa: E402
import openmeteo  # noqa: E402
import lcd as L  # noqa: E402
from settings import CFG_PATH, CYCLE_OPTIONS, DEFAULT_CONFIG, PROVIDERS, VERSION, load_cfg, save_cfg  # noqa: E402,F401

APP = 'Weather'
LOG_DIR = os.path.join(os.environ.get('LOCALAPPDATA', '.'), APP)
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


class App:
    """Screens: 'main' (weather for the current place), 'settings', and 'picker' (a list of options).

    With several active places the main screen cycles through them every cfg['cycle_secs'] seconds
    (Left/Right on the main screen step through them by hand).
    """

    def __init__(self, cfg):
        self.cfg = cfg
        self.screen = 'main'
        self.picker = None      # (title, [(value, label)], on_pick, multi)
        self.sel = 0
        self.dirty = True
        self.cache = {}         # (provider, place, units) -> {'data', 'error', 'at'}
        self.fetching = False
        self.deadline = time.monotonic() + self.cfg['cycle_secs']
        self.page = 'now'       # main-screen page: 'now' or 'hourly' (Up/Down switch)

    # ---- places
    def active(self):
        return [self.find(n) for n in self.cfg['active_locations']]

    def find(self, name):
        for loc in self.cfg['locations']:
            if loc['name'] == name:
                return loc
        return self.cfg['locations'][0]

    def location(self):
        return self.find(self.cfg['location'])

    def key_for(self, loc):
        return (self.cfg['provider'], loc['name'], self.cfg['units'])

    def entry(self):
        return self.cache.get(self.key_for(self.location()))

    def step(self, delta):
        names = self.cfg['active_locations']
        if len(names) > 1:
            i = names.index(self.cfg['location']) if self.cfg['location'] in names else 0
            self.cfg['location'] = names[(i + delta) % len(names)]
        self.deadline = time.monotonic() + self.cfg['cycle_secs']
        self.dirty = True

    def tick(self):
        """Move to the next place when the cycle time is up."""
        now = time.monotonic()
        if self.screen != 'main' or len(self.cfg['active_locations']) < 2:
            self.deadline = now + self.cfg['cycle_secs']
            return
        if now >= self.deadline:
            self.step(1)

    # ---- fetching
    def refresh_secs(self):
        if self.cfg['provider'] == 'met':   # free plan: 360 calls/day, 2 calls per refresh
            return max(30 * 60, len(self.cfg['active_locations']) * 2 * 86400 / 300)
        return REFRESH_SECS

    def maybe_refresh(self):
        """Start one background fetch for the next stale or missing place (current place first)."""
        if self.fetching:
            return
        cur = self.location()
        order = [cur] + [loc for loc in self.active() if loc is not cur]
        now = time.monotonic()
        for loc in order:
            e = self.cache.get(self.key_for(loc))
            ttl = self.refresh_secs() if e and e['data'] else 60
            if e is None or now - e['at'] > ttl:
                self.fetching = True
                threading.Thread(target=self._fetch, args=(self.key_for(loc), loc), daemon=True).start()
                return

    def _fetch(self, key, loc):
        provider, _, units = key
        data = error = None
        try:
            if provider == 'bbc':
                data = bbc.fetch(loc['geonames'], units)
            elif provider == 'open':
                data = openmeteo.fetch(loc['lat'], loc['lon'], units,
                                       self.cfg.get('open_meteo_model', 'ukmo_seamless'))
            else:
                data = metoffice.fetch(loc['lat'], loc['lon'], self.cfg.get('met_office_api_key', ''), units)
            log.info('fetched %s %s: %s', provider, loc['name'], data['temp'])
        except metoffice.MissingKey:
            error = 'No Met Office API key'
            log.warning('Met Office selected but met_office_api_key is empty in %s', CFG_PATH)
        except Exception as e:
            log.warning('fetch failed: %s', e)
            error = 'Offline - ' + (str(e)[:40] or type(e).__name__)
        old = self.cache.get(key)
        # keep showing the last good data if a refresh fails
        self.cache[key] = {'data': data or (old and old['data']), 'error': None if data else error,
                           'at': time.monotonic()}
        self.fetching = False
        self.dirty = True

    # ---- settings screens
    def provider_label(self):
        return dict(PROVIDERS).get(self.cfg['provider'], self.cfg['provider'])

    def cycle_label(self):
        return dict(CYCLE_OPTIONS).get(self.cfg['cycle_secs'], f"{self.cfg['cycle_secs']}s")

    def settings_rows(self):
        n = len(self.cfg['active_locations'])
        rows = [('Weather source', self.provider_label()),
                ('Places', self.cfg['active_locations'][0] if n == 1 else f'{n} places'),
                ('Cycle every', self.cycle_label() if n > 1 else 'n/a'),
                ('Units', '°' + self.cfg['units'])]
        if self.cfg['provider'] == 'met':
            rows.append(('Met Office API key', 'set' if self.cfg['met_office_api_key'] else 'not set'))
        rows.append(('Back', ''))
        return rows

    def open_picker(self, title, options, current, key, multi=False):
        def on_pick(v):
            self.cfg[key] = v
        self.picker = (title, options, on_pick, multi)
        self.sel = 0 if multi else next((i for i, (v, _) in enumerate(options) if v == current), 0)
        self.screen = 'picker'

    # ---- input
    def toggle_place(self, name):
        act = self.cfg['active_locations']
        if name in act:
            if len(act) > 1:
                act.remove(name)
                if self.cfg['location'] == name:
                    self.cfg['location'] = act[0]
        else:
            act.append(name)
        order = [loc['name'] for loc in self.cfg['locations']]
        act.sort(key=order.index)

    def activate(self):
        if self.screen == 'picker':
            title, options, on_pick, multi = self.picker
            if multi:
                self.toggle_place(options[self.sel][0])
                save_cfg(self.cfg)
            else:
                on_pick(options[self.sel][0])
                save_cfg(self.cfg)
                self.screen, self.sel = 'settings', 0
        elif self.screen == 'settings':
            label = self.settings_rows()[self.sel][0]
            if label == 'Weather source':
                self.open_picker('Weather source', PROVIDERS, self.cfg['provider'], 'provider')
            elif label == 'Places':
                opts = [(loc['name'], loc['name']) for loc in self.cfg['locations']]
                self.open_picker('Places (OK toggles)', opts, None, None, multi=True)
            elif label == 'Cycle every' and len(self.cfg['active_locations']) > 1:
                self.open_picker('Cycle every', list(CYCLE_OPTIONS), self.cfg['cycle_secs'], 'cycle_secs')
            elif label == 'Units':
                self.open_picker('Units', [('C', 'Celsius (°C)'), ('F', 'Fahrenheit (°F)')],
                                 self.cfg['units'], 'units')
            elif label == 'Back':
                self.screen = 'main'
            # 'Met Office API key' is entered in the Configure dialog (no keyboard on the LCD)
        else:
            self.screen, self.sel = 'settings', 0
        self.dirty = True

    def back(self):
        self.screen = {'picker': 'settings', 'settings': 'main'}.get(self.screen, 'main')
        self.sel = 0
        self.dirty = True

    def key(self, bit):
        if self.screen == 'main' and bit in (L.BTN_LEFT, L.BTN_RIGHT):
            self.step(1 if bit == L.BTN_RIGHT else -1)
            return
        if self.screen == 'main' and bit in (L.BTN_UP, L.BTN_DOWN):
            self.page = 'hourly' if self.page == 'now' else 'now'
            self.dirty = True
            return
        if bit == L.BTN_MENU:
            self.screen, self.sel = ('main', 0) if self.screen != 'main' else ('settings', 0)
        elif bit == L.BTN_OK or (bit == L.BTN_RIGHT and self.screen != 'main'):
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

    def draw_header(self, d):
        names = self.cfg['active_locations']
        clock = time.strftime('%H:%M')
        cw = d.textlength(clock, font=F_MID)
        d.text((W - 14 - cw, 8), clock, font=F_MID, fill=DIM)
        right = W - 14 - cw - 8
        if len(names) > 1:
            tag = f"{names.index(self.cfg['location']) + 1}/{len(names)}"
            d.text((right - d.textlength(tag, font=F_SMALL), 11), tag, font=F_SMALL, fill=DIM)
            right -= d.textlength(tag, font=F_SMALL) + 8
        name = self.location()['name']
        while name and d.textlength(name, font=F_MIDB) > right - 14:
            name = name[:-1]
        d.text((14, 8), name, font=F_MIDB, fill=FG)

    def draw_main(self, d):
        u = '°' + self.cfg['units']
        self.draw_header(d)
        e = self.entry()
        data = e and e['data']
        if not data:
            msg = (e and e['error']) or ('Loading ' + self.provider_label() + '...')
            d.text((14, 100), msg, font=F_MID, fill=FG)
            if msg == 'No Met Office API key':
                d.text((14, 128), 'In LCD Manager, select Weather', font=F_SMALL, fill=DIM)
                d.text((14, 144), 'and click Configure to enter one.', font=F_SMALL, fill=DIM)
            d.text((14, 212), 'OK or Menu: settings', font=F_SMALL, fill=DIM)
            return
        if self.page == 'hourly':
            self.draw_hourly(d, data, u)
            return
        t = data['temp']
        d.text((12, 24), f"{t}{u}" if t is not None else '--', font=F_TEMP, fill=FG)
        icons.draw(d, data['wtype'], 216, 28, 92)
        d.text((14, 92), data['cond'] or '', font=F_MIDB, fill=FG)
        feels = f"Feels like {data['feels']}{u}" if data['feels'] is not None else ''
        d.text((14, 114), feels, font=F_MID, fill=DIM)
        if data.get('sunrise') or data.get('sunset'):
            sun = f"↑ {data.get('sunrise') or '--:--'}  ↓ {data.get('sunset') or '--:--'}"
            d.text((W - 14 - d.textlength(sun, font=F_SMALL), 118), sun, font=F_SMALL, fill=(255, 205, 60))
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

    def draw_hourly(self, d, data, u):
        """Next 8 hours as a 4x2 grid: time, icon, temperature, chance of rain."""
        hours = data.get('hours') or []
        if not hours:
            d.text((14, 100), 'No hourly forecast available', font=F_MID, fill=FG)
            return
        cw, ch = (W - 16) // 4, 94
        for i, h in enumerate(hours[:8]):
            x, y = 8 + (i % 4) * cw, 34 + (i // 4) * (ch + 6)
            d.rounded_rectangle((x + 2, y, x + cw - 2, y + ch), 8, fill=(20, 60, 110))
            label = 'Now' if i == 0 and h['label'][:2] == time.strftime('%H') else h['label']
            d.text((x + cw / 2 - d.textlength(label, font=F_SMALL) / 2, y + 4), label, font=F_SMALL, fill=FG)
            icons.draw(d, h['wtype'], x + cw / 2 - 18, y + 20, 36)
            t = f"{h['temp']}\u00b0" if h['temp'] is not None else '-'
            d.text((x + cw / 2 - d.textlength(t, font=F_MIDB) / 2, y + 58), t, font=F_MIDB, fill=FG)
            if h['precip'] is not None:
                r = f"{h['precip']}%"
                d.text((x + cw / 2 - d.textlength(r, font=F_SMALL) / 2, y + 77), r, font=F_SMALL,
                       fill=(120, 190, 255))

    def draw_list(self, d):
        if self.screen == 'picker':
            title, options = self.picker[0], [label for _, label in self.picker[1]]
            values, checks = [''] * len(options), set()
            if self.picker[3]:   # multi-select: show which places are active
                checks = {i for i, (v, _) in enumerate(self.picker[1]) if v in self.cfg['active_locations']}
        else:
            title = 'Settings'
            rows = self.settings_rows()
            options, values, checks = [r[0] for r in rows], [r[1] for r in rows], set()
        d.text((14, 8), title, font=F_BIG if len(title) < 14 else F_MIDB, fill=FG)
        per = 7
        top = max(0, min(self.sel - per // 2, len(options) - per))
        for i in range(top, min(len(options), top + per)):
            y = 54 + (i - top) * 24
            if i == self.sel:
                d.rounded_rectangle((8, y - 2, W - 8, y + 22), 6, fill=(30, 130, 220))
            d.text((16, y), options[i], font=F_MID, fill=FG)
            if i in checks:   # drawn tick (the font has no check glyph)
                x = W - 34
                d.line([(x, y + 11), (x + 5, y + 17), (x + 15, y + 4)], fill=(120, 255, 140), width=3)
            if values[i]:
                x = W - 16 - d.textlength(values[i], font=F_MID)
                d.text((x, y), values[i], font=F_MID, fill=FG if i == self.sel else DIM)
        d.text((14, 224), 'OK select   Cancel back   Menu exit', font=F_SMALL, fill=DIM)
        ver = f'v{VERSION}'
        d.text((W - 10 - d.textlength(ver, font=F_SMALL), 224), ver, font=F_SMALL, fill=DIM)


def exe_path():
    buf = ctypes.create_unicode_buffer(1024)
    ctypes.windll.kernel32.GetModuleFileNameW(None, buf, 1024)
    return buf.value


def open_configure():
    """Run the Configure dialog in its own process (Tk wants its own main thread)."""
    try:
        subprocess.Popen([exe_path(), '--configure'], close_fds=True)
    except OSError:
        log.exception('could not open the configure dialog')


def cfg_mtime():
    try:
        return os.path.getmtime(CFG_PATH)
    except OSError:
        return 0.0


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
    if '--configure' in sys.argv:
        import configure
        configure.main()
        return
    if not single_instance():
        return
    lcd = L.Lcd(APP)
    app = App(load_cfg())
    log.info('started, version %s', VERSION)
    held, last_min, seen_cfg = 0, '', cfg_mtime()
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
            if lcd.configure_requested():
                open_configure()
            if cfg_mtime() != seen_cfg:   # saved by the Configure dialog
                seen_cfg = cfg_mtime()
                app.cfg = load_cfg()
                app.screen, app.dirty = 'main', True
                log.info('config reloaded')
            b = lcd.buttons()
            pressed, held = b & ~held, b
            for bit, name in L.BTN_NAMES.items():
                if pressed & bit:
                    log.debug('button %s', name)
                    app.key(bit)
            app.tick()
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
