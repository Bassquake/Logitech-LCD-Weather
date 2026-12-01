"""BBC Weather provider.

Uses the JSON endpoints behind bbc.co.uk/weather (unofficial, may change):
  observation/<geonameid>          nearest station's latest reading
  forecast/aggregated/<geonameid>  10 day summary + hourly detail

fetch() returns a normalised dict the UI draws, so a Met Office provider can return the same shape:
  place, station, updated, temp, feels, cond, wtype, wind, wind_dir, gust, humidity, precip,
  pressure, sunrise, sunset, hours[{label, temp, wtype, precip}], days[{date, max, min, wtype, cond, precip}]   (temps in the requested unit)
"""
import json
import time
import urllib.request

BASE = 'https://weather-broker-cdn.api.bbci.co.uk/en/'
UA = 'LCDWeather/1.0 (personal LCD applet)'


def _get(path):
    req = urllib.request.Request(BASE + path, headers={'User-Agent': UA})
    with urllib.request.urlopen(req, timeout=20) as r:
        return json.load(r)


def fetch(geonames_id, units='C'):
    u = units.upper()
    fc = _get(f'forecast/aggregated/{geonames_id}')
    try:
        obs = _get(f'observation/{geonames_id}')
    except Exception:
        obs = {}

    days = []
    for f in fc.get('forecasts', []):
        r = (f.get('summary') or {}).get('report')
        if r:
            days.append({'date': r['localDate'], 'max': r.get(f'maxTemp{u}'), 'min': r.get(f'minTemp{u}'),
                         'wtype': r.get('weatherType'), 'cond': r.get('weatherTypeText'),
                         'precip': r.get('precipitationProbabilityInPercent')})

    # Hourly slot closest to now (slots are in the location's local time).
    hourly = [h for f in fc.get('forecasts', [])[:2]
              for h in (f.get('detailed') or {}).get('reports', [])]
    now_key = time.strftime('%Y-%m-%d %H:00')
    cur = next((h for h in hourly if f"{h['localDate']} {h['timeslot']}" >= now_key),
               hourly[0] if hourly else {})
    idx = hourly.index(cur) if cur in hourly else 0
    hours = [{'label': h['timeslot'], 'temp': h.get(f'temperature{u}'), 'wtype': h.get('weatherType'),
              'precip': h.get('precipitationProbabilityInPercent')} for h in hourly[idx:idx + 12]]
    today = (fc.get('forecasts') or [{}])[0].get('summary', {}).get('report', {})

    o = (obs.get('observations') or [{}])[0]
    o_temp = (o.get('temperature') or {}).get(u)
    temp = o_temp if o_temp is not None else cur.get(f'temperature{u}')
    speed_key = 'windSpeedMph' if u == 'F' else 'windSpeedKph'
    return {
        'place': (fc.get('location') or {}).get('name', ''),
        'station': (obs.get('station') or {}).get('name', '').title(),
        'updated': time.strftime('%H:%M'),
        'temp': temp,
        'feels': cur.get(f'feelsLikeTemperature{u}'),
        'cond': cur.get('weatherTypeText'),
        'wtype': cur.get('weatherType'),
        'wind': cur.get(speed_key),
        'wind_unit': 'mph' if u == 'F' else 'km/h',
        'wind_dir': cur.get('windDirectionAbbreviation'),
        'gust': cur.get('gustSpeedMph' if u == 'F' else 'gustSpeedKph'),
        'humidity': o.get('humidityPercent') or cur.get('humidity'),
        'precip': cur.get('precipitationProbabilityInPercent'),
        'pressure': cur.get('pressure'),
        'sunrise': today.get('sunrise'),
        'sunset': today.get('sunset'),
        'days': days,
        'hours': hours,
    }
