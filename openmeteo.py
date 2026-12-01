"""Open-Meteo provider (open-meteo.com): free for non-commercial use, no API key.

By default it asks for the UK Met Office model ("ukmo_seamless"); set "open_meteo_model" in config.json
to e.g. "best_match" for locations outside the UK. Weather codes are WMO codes, mapped here to the
BBC-style codes that icons.py draws. Returns the same dict shape as bbc.fetch().
"""
import json
import time
import urllib.parse
import urllib.request

BASE = 'https://api.open-meteo.com/v1/forecast'
UA = 'LCDWeather/1.0 (personal LCD applet)'

# WMO code -> (description, BBC day code, BBC night code)
WMO = {
    0: ('Clear sky', 1, 0), 1: ('Mainly clear', 3, 2), 2: ('Partly cloudy', 3, 2), 3: ('Overcast', 8, 8),
    45: ('Fog', 6, 6), 48: ('Freezing fog', 6, 6),
    51: ('Light drizzle', 11, 11), 53: ('Drizzle', 11, 11), 55: ('Heavy drizzle', 11, 11),
    56: ('Freezing drizzle', 18, 18), 57: ('Freezing drizzle', 18, 18),
    61: ('Light rain', 12, 12), 63: ('Rain', 12, 12), 65: ('Heavy rain', 15, 15),
    66: ('Freezing rain', 18, 18), 67: ('Freezing rain', 18, 18),
    71: ('Light snow', 24, 24), 73: ('Snow', 24, 24), 75: ('Heavy snow', 27, 27), 77: ('Snow grains', 24, 24),
    80: ('Light showers', 10, 9), 81: ('Showers', 10, 9), 82: ('Heavy showers', 14, 13),
    85: ('Snow showers', 23, 22), 86: ('Heavy snow showers', 26, 25),
    95: ('Thunderstorm', 30, 30), 96: ('Thunderstorm, hail', 30, 30), 99: ('Thunderstorm, hail', 30, 30),
}
COMPASS = ['N', 'NNE', 'NE', 'ENE', 'E', 'ESE', 'SE', 'SSE', 'S', 'SSW', 'SW', 'WSW', 'W', 'WNW', 'NW', 'NNW']


def _get(lat, lon, units, model):
    q = {
        'latitude': lat, 'longitude': lon, 'timezone': 'auto', 'forecast_days': 7,
        'current': 'temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,'
                   'pressure_msl,wind_speed_10m,wind_direction_10m,wind_gusts_10m',
        'hourly': 'precipitation_probability,temperature_2m,weather_code,is_day',
        'daily': 'weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,'
                 'sunrise,sunset',
        'temperature_unit': 'fahrenheit' if units == 'F' else 'celsius',
        'wind_speed_unit': 'mph' if units == 'F' else 'kmh',
    }
    if model:
        q['models'] = model
    req = urllib.request.Request(BASE + '?' + urllib.parse.urlencode(q), headers={'User-Agent': UA})
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.load(r)


def _code(wmo, night=False):
    d = WMO.get(wmo)
    return (d[0], d[2] if night else d[1]) if d else (None, None)


def _r(v):
    return None if v is None else round(v)


def parse(doc, units='C'):
    u = units.upper()
    cur = doc.get('current') or {}
    daily = doc.get('daily') or {}
    hourly = doc.get('hourly') or {}

    cond, wtype = _code(cur.get('weather_code'), night=not cur.get('is_day', 1))
    deg = cur.get('wind_direction_10m')

    precip = None  # probability for the current hour
    hour = (cur.get('time') or '')[:13]
    for t, p in zip(hourly.get('time', []), hourly.get('precipitation_probability', [])):
        if t[:13] == hour:
            precip = p
            break

    htimes = hourly.get('time', [])
    start = next((i for i, t in enumerate(htimes) if t[:13] == hour), 0)
    hours = []
    for i in range(start, min(start + 12, len(htimes))):
        _, hw = _code((hourly.get('weather_code') or [None] * len(htimes))[i],
                      night=not (hourly.get('is_day') or [1] * len(htimes))[i])
        hours.append({'label': htimes[i][11:16], 'temp': _r((hourly.get('temperature_2m') or [None] * len(htimes))[i]),
                      'wtype': hw, 'precip': (hourly.get('precipitation_probability') or [None] * len(htimes))[i]})

    days = []
    n = len(daily.get('time', []))
    for i in range(n):
        dc, dt = _code((daily.get('weather_code') or [None] * n)[i])
        days.append({'date': daily['time'][i],
                     'max': _r((daily.get('temperature_2m_max') or [None] * n)[i]),
                     'min': _r((daily.get('temperature_2m_min') or [None] * n)[i]),
                     'wtype': dt, 'cond': dc,
                     'precip': (daily.get('precipitation_probability_max') or [None] * n)[i]})

    def hhmm(key):
        v = (daily.get(key) or [None])[0]
        return v[11:16] if v else None

    return {
        'place': '',
        'station': 'Open-Meteo',
        'updated': time.strftime('%H:%M'),
        'temp': _r(cur.get('temperature_2m')),
        'feels': _r(cur.get('apparent_temperature')),
        'cond': cond,
        'wtype': wtype,
        'wind': _r(cur.get('wind_speed_10m')),
        'wind_unit': 'mph' if u == 'F' else 'km/h',
        'wind_dir': None if deg is None else COMPASS[int((deg % 360) / 22.5 + .5) % 16],
        'gust': _r(cur.get('wind_gusts_10m')),
        'humidity': _r(cur.get('relative_humidity_2m')),
        'precip': precip,
        'pressure': _r(cur.get('pressure_msl')),
        'sunrise': hhmm('sunrise'),
        'sunset': hhmm('sunset'),
        'days': days,
        'hours': hours,
    }


def fetch(lat, lon, units='C', model='ukmo_seamless'):
    return parse(_get(lat, lon, units.upper(), model), units)
