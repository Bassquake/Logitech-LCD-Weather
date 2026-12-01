"""Writes defaults.h: the Python home and weather.pyw path baked into LCDWeather.exe as a fallback
for when LCD Manager starts it somewhere Weather.ini can't be read."""
import os
import sys

script = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'weather.pyw'))


def q(p):
    return 'L"' + p.replace('\\', '\\\\') + '"'


with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'defaults.h'), 'w') as f:
    f.write('#define DEFAULT_HOME %s\n#define DEFAULT_SCRIPT %s\n' % (q(sys.base_prefix), q(script)))
