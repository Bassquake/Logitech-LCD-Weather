r"""Settings shared by the applet (weather.pyw) and its Configure dialog (configure.py).

Stored in %APPDATA%\Weather\config.json.
"""
import json
import logging
import os

APP = 'Weather'
VERSION = '1.0'   # keep in step with VER_NUM / VER_STR in bridge/launcher.rc
CFG_DIR = os.path.join(os.environ.get('APPDATA', '.'), APP)
CFG_PATH = os.path.join(CFG_DIR, 'config.json')
log = logging.getLogger('weather.settings')

PROVIDERS = [
    ('bbc', 'BBC Weather'),
    ('met', 'Met Office'),
    ('open', 'Open-Meteo'),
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
# Cycle intervals offered in the Configure dialog and on the LCD: (seconds, label)
CYCLE_OPTIONS = [(1, '1s'), (5, '5s'), (10, '10s'), (60, '1m'), (600, '10m'), (1800, '30m'), (3600, '1hr')]
DEFAULT_CONFIG = {
    'provider': 'bbc',
    'location': 'London',            # the place currently shown
    'active_locations': ['London'],  # places to show / cycle through (names from 'locations')
    'cycle_secs': 10,                # seconds between places when more than one is active
    'units': 'C',
    'open_meteo_model': 'ukmo_seamless',  # UK Met Office model; use 'best_match' outside the UK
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
    known = [loc['name'] for loc in cfg['locations']]
    active = [n for n in cfg.get('active_locations') or [] if n in known]
    if not active:   # older configs only had 'location'
        active = [cfg['location'] if cfg.get('location') in known else known[0]]
    cfg['active_locations'] = list(dict.fromkeys(active))
    if cfg.get('location') not in cfg['active_locations']:
        cfg['location'] = cfg['active_locations'][0]
    if cfg.get('cycle_secs') not in [v for v, _ in CYCLE_OPTIONS]:
        cfg['cycle_secs'] = 10
    return cfg


def save_cfg(cfg):
    try:
        os.makedirs(CFG_DIR, exist_ok=True)
        with open(CFG_PATH, 'w', encoding='utf-8') as f:
            json.dump(cfg, f, indent=2)
    except OSError:
        log.exception('saving config')
