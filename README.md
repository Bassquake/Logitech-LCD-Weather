# LCDWeather 1.0

A "Weather" applet for the 320x240 colour LCD on SpacePilot Pro / G19 (Logitech GamePanel LCD Manager).
`LCDWeather.exe` is a small launcher hosting Python and running `weather.pyw`;
`lglcd_bridge.dll` wraps the LCD SDK.

![Onscreen!](https://github.com/Bassquake/Logitech-LCD-Weather/blob/main/assets/20261201_181857.jpg)

Simply copy LCDWeather.exe (as admin) from Releases to **C:\Program Files\Logitech\GamePanel Software\LCD Manager\Applets\**. LCD Manager lists it as "Weather" and starts it at login.

## Status 

BBC Weather works: current conditions, feels-like, wind/humidity/rain chance and a 4-day
outlook, refreshed every 15 minutes (`bbc.py`, using the unofficial JSON endpoints behind bbc.co.uk/weather).

The Met Office source (`metoffice.py`, Weather DataHub Global Spot API) needs a free API key from
datahub.metoffice.gov.uk: put it in `met_office_api_key` in `config.json`. It refreshes every 30 minutes
(free plan: 360 calls/day).

A third source, Open-Meteo (`openmeteo.py`), needs no key: it uses the UK Met Office model by default
(`open_meteo_model` in `config.json`; use `best_match` outside the UK). Settings (source, location, units) are on the LCD:
OK or Menu opens them; they are saved to `%APPDATA%\Weather\config.json`, where you can also add locations
(name + GeoNames id + lat/lon).

## Build / install
1. `install.cmd` – installs Pillow, writes `%APPDATA%\Weather\Weather.ini` (Python home + script path).
2. `bridge\build.cmd` – builds `lglcd_bridge.dll` and `LCDWeather.exe` (needs Visual Studio Build Tools).
3. Copy `LCDWeather.exe` (as admin) to `C:\Program Files\Logitech\GamePanel Software\LCD Manager\Applets\`.
   LCD Manager lists it as "Weather" and starts it at login.

Log: `%LOCALAPPDATA%\Weather\weather.log` (`LCDWeather.exe --debug` logs buttons).

## Configure
In LCD Manager select Weather and click **Configure...** (`configure.py`, run as `LCDWeather.exe --configure`):
pick the source, search for any place worldwide (Open-Meteo geocoder), choose units and enter the Met Office
key. The applet reloads the saved `config.json` automatically.

## Path shown in LCD Manager
LCD Manager records the path of the exe that first registered the applet. Always start the copy in
`...\LCD Manager\Applets` (not the one in this folder) while LCD Manager is running, or it will list the wrong
path. To fix it: stop the applet, right-click it in LCD Manager > Remove, then start the Applets copy.

## Several places
Configure lets you add any number of places (saved list or worldwide search), reorder them and pick a cycle
time (1s, 5s, 10s, 1m, 10m, 30m, 1hr). With two or more, the main screen shows `n/total` and a countdown
in the header and moves to the next place when it reaches zero; Left/Right step through them by hand.
On the LCD, Settings > Places toggles places on/off. Met Office refreshes less often as places are added
(to stay under the free 360 calls/day).

## Pages
On the main screen, Up/Down switch between the current conditions and the next 8 hours (time, icon, temperature,
chance of rain). Left/Right (or the cycle timer) change place and keep the page you are on.

## Portable release

`bridge\build.cmd`, then `powershell -File package.ps1` builds `dist\LCDWeather-v<ver>.zip`: the launcher plus a
`LCDWeather\` folder holding the scripts, `lglcd_bridge.dll`, Pillow and a trimmed Python runtime. If
`LCDWeather\python\` sits next to the exe, the launcher uses it and ignores `Weather.ini`, so nothing else
needs installing (only Logitech LCD Manager). On the target PC, unzip and run `Install.cmd` as administrator.
