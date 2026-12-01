# LCDWeather

A "Weather" applet for the 320x240 colour LCD on SpacePilot Pro / G19 (Logitech GamePanel LCD Manager).
Same design as LCDYouTube: `LCDWeather.exe` is a small launcher hosting Python and running `weather.pyw`;
`lglcd_bridge.dll` wraps the LCD SDK.

**Status:** BBC Weather works: current conditions, feels-like, wind/humidity/rain chance and a 4-day
outlook, refreshed every 15 minutes (`bbc.py`, using the unofficial JSON endpoints behind bbc.co.uk/weather).
The Met Office source (`metoffice.py`, Weather DataHub Global Spot API) needs a free API key from
datahub.metoffice.gov.uk: put it in `met_office_api_key` in `config.json`. It refreshes every 30 minutes
(free plan: 360 calls/day).
Settings (source, location, units) are on the LCD:
OK or Menu opens them; they are saved to `%APPDATA%\Weather\config.json`, where you can also add locations
(name + GeoNames id + lat/lon).

## Build / install
1. `install.cmd` – installs Pillow, writes `%APPDATA%\Weather\Weather.ini` (Python home + script path).
2. `bridge\build.cmd` – builds `lglcd_bridge.dll` and `LCDWeather.exe` (needs Visual Studio Build Tools).
3. Copy `LCDWeather.exe` (as admin) to `C:\Program Files\Logitech\GamePanel Software\LCD Manager\Applets\`.
   LCD Manager lists it as "Weather" and starts it at login.

Log: `%LOCALAPPDATA%\Weather\weather.log` (`LCDWeather.exe --debug` logs buttons).
