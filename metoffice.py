"""Met Office provider (Weather DataHub, "Global Spot" site-specific forecast).

Needs a free DataHub API key (https://datahub.metoffice.gov.uk, free plan: 360 calls/day) in
config.json as "met_office_api_key" (or the MET_OFFICE_API_KEY environment variable).

  GET https://data.hub.api.metoffice.gov.uk/sitespecific/v0/point/{hourly|daily}
      ?latitude=..&longitude=..&includeLocationName=true&excludeParameterMetadata=true
      header: apikey: <key>

Hourly field names/units were verified against Met Office's published sample (temperatures degC,
wind m/s, pressure Pa, times UTC). The daily endpoint has no published sample, so its fields are read
defensively (see _daily_field). significantWeatherCode uses the same 0-30 table as BBC Weather.
Returns the same dict shape as bbc.fetch().
"""
import json
import logging
import os
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone

log = logging.getLogger('weather.metoffice')
LOG_DIR = os.path.join(os.environ.get('LOCALAPPDATA', '.'), 'Weather')
BASE = 'https://data.hub.api.metoffice.gov.uk/sitespecific/v0/point/'
UA = 'LCDWeather/1.0 (personal LCD applet)'


class MissingKey(Exception):
    pass


def _get(step, lat, lon, key):
    q = urllib.parse.urlencode({'latitude': lat, 'longitude': lon, 'includeLocationName': 'true',
                                'excludeParameterMetadata': 'true'})
    req = urllib.request.Request(f'{BASE}{step}?{q}', headers={'apikey': key, 'accept': 'application/json',
                                                               'User-Agent': UA})
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.load(r)


def _series(doc):
    f = (doc.get('features') or [{}])[0]
    return (f.get('properties') or {}).get('timeSeries') or [], f.get('properties') or {}


def _parse_time(s):
    return datetime.strptime(s, '%Y-%m-%dT%H:%MZ').replace(tzinfo=timezone.utc)


def _t(c, units):
    if c is None:
        return None
    return round(c * 9 / 5 + 32) if units == 'F' else round(c)


def _wind(ms, units):
    if ms is None:
        return None
    return round(ms * 2.23694) if units == 'F' else round(ms * 3.6)


COMPASS = ['N', 'NNE', 'NE', 'ENE', 'E', 'ESE', 'SE', 'SSE', 'S', 'SSW', 'SW', 'WSW', 'W', 'WNW', 'NW', 'NNW']


def _compass(deg):
    return None if deg is None else COMPASS[int((deg % 360) / 22.5 + .5) % 16]


# Descriptions for the Met Office significant weather codes.
CODES = {0: 'Clear night', 1: 'Sunny day', 2: 'Partly cloudy', 3: 'Partly cloudy', 5: 'Mist', 6: 'Fog',
         7: 'Cloudy', 8: 'Overcast', 9: 'Light rain shower', 10: 'Light rain shower', 11: 'Drizzle',
         12: 'Light rain', 13: 'Heavy rain shower', 14: 'Heavy rain shower', 15: 'Heavy rain',
         16: 'Sleet shower', 17: 'Sleet shower', 18: 'Sleet', 19: 'Hail shower', 20: 'Hail shower',
         21: 'Hail', 22: 'Light snow shower', 23: 'Light snow shower', 24: 'Light snow',
         25: 'Heavy snow shower', 26: 'Heavy snow shower', 27: 'Heavy snow', 28: 'Thunder shower',
         29: 'Thunder shower', 30: 'Thunder'}


def _daily_field(entry, *needles):
    """First numeric value whose key contains all needles (case-insensitive), e.g. ('day','max','temp')."""
    for k, v in entry.items():
        kl = k.lower()
        if all(n in kl for n in needles) and isinstance(v, (int, float)):
            return v
    return None


def parse(hourly_doc, daily_doc, units='C', now=None):
    """Build the normalised dict from the two API responses (pure function, testable offline)."""
    u = units.upper()
    now = now or datetime.now(timezone.utc)
    hours, props = _series(hourly_doc)
    cur = {}
    for h in hours:  # latest slot not after now
        if _parse_time(h['time']) <= now:
            cur = h
    if not cur and hours:
        cur = hours[0]

    idx = hours.index(cur) if cur in hours else 0
    hour_list = []
    for h in hours[idx:idx + 12]:
        c = h.get('significantWeatherCode')
        hour_list.append({'label': _parse_time(h['time']).astimezone().strftime('%H:%M'),
                          'temp': _t(h.get('screenTemperature'), u), 'wtype': c,
                          'precip': h.get('probOfPrecipitation')})

    today = time.strftime('%Y-%m-%d')
    days = []
    for d in _series(daily_doc)[0] if daily_doc else []:
        date = d.get('time', '')[:10]
        if date < today:
            continue
        code = _daily_field(d, 'day', 'significantweathercode')
        if code is None:
            code = _daily_field(d, 'significantweathercode')
        days.append({'date': date,
                     'max': _t(_daily_field(d, 'max', 'screentemperature'), u),
                     'min': _t(_daily_field(d, 'min', 'screentemperature'), u),
                     'wtype': int(code) if code is not None else None,
                     'cond': CODES.get(int(code)) if code is not None else None,
                     'precip': _daily_field(d, 'day', 'probabilityofprecipitation')
                     or _daily_field(d, 'probofprecipitation')})
    days = days[:10]

    code = cur.get('significantWeatherCode')
    pressure = cur.get('mslp')
    return {
        'place': (props.get('location') or {}).get('name', ''),
        'station': '',
        'updated': time.strftime('%H:%M'),
        'temp': _t(cur.get('screenTemperature'), u),
        'feels': _t(cur.get('feelsLikeTemperature'), u),
        'cond': CODES.get(code),
        'wtype': code,
        'wind': _wind(cur.get('windSpeed10m'), u),
        'wind_unit': 'mph' if u == 'F' else 'km/h',
        'wind_dir': _compass(cur.get('windDirectionFrom10m')),
        'gust': _wind(cur.get('windGustSpeed10m'), u),
        'humidity': round(cur['screenRelativeHumidity']) if cur.get('screenRelativeHumidity') is not None else None,
        'precip': cur.get('probOfPrecipitation'),
        'pressure': round(pressure / 100) if pressure else None,
        'sunrise': None,
        'sunset': None,
        'days': days,
        'hours': hour_list,
    }


def _log_daily(daily, lat, lon, days):
    r"""Record what the daily endpoint returned, so the field names can be checked.

    Writes the latest raw response (no API key in it) to %LOCALAPPDATA%\Weather\metoffice_daily.json
    and summarises it in weather.log.
    """
    series = _series(daily)[0] if daily else []
    keys = sorted(series[0].keys()) if series else []
    log.info('Met Office daily: %d entries, fields: %s', len(series), ', '.join(keys) or '(none)')
    if series and not days:
        log.warning('Met Office daily: entries returned but none matched the expected field names '
                    '(max/min screen temperature, significantWeatherCode); see metoffice_daily.json')
    elif days and any(d['max'] is None or d['min'] is None or d['wtype'] is None for d in days):
        log.warning('Met Office daily: some max/min/weather code values were not found; first entry: %s',
                    json.dumps(series[0]) if series else '')
    try:
        os.makedirs(LOG_DIR, exist_ok=True)
        with open(os.path.join(LOG_DIR, 'metoffice_daily.json'), 'w', encoding='utf-8') as f:
            json.dump({'fetched': time.strftime('%Y-%m-%d %H:%M:%S'), 'latitude': lat, 'longitude': lon,
                       'parsed_days': days, 'response': daily}, f, indent=2)
    except OSError:
        log.exception('writing metoffice_daily.json')


def fetch(lat, lon, api_key, units='C'):
    key = api_key or os.environ.get('MET_OFFICE_API_KEY', '')
    if not key:
        raise MissingKey('Met Office needs an API key: set met_office_api_key in config.json')
    hourly = _get('hourly', lat, lon, key)
    try:
        daily = _get('daily', lat, lon, key)
    except urllib.error.HTTPError as e:
        daily = {}
        log.warning('Met Office daily request failed: HTTP %s %s %s', e.code, e.reason,
                    e.read(300).decode('utf-8', 'replace'))
    except Exception as e:
        daily = {}
        log.warning('Met Office daily request failed: %s', e)
    out = parse(hourly, daily, units)
    _log_daily(daily, lat, lon, out['days'])
    return out
