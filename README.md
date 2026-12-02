# LCDWeather

Runs on Windows (described first) and on [Linux](#linux) (x64 and arm64).

A "Weather" applet for the 320x240 colour LCD on the SpacePilot Pro (QVGA devices such as the G19 use the same
interface, but are untested), running under Logitech GamePanel LCD Manager.

It is a single native C++ program, `LCDWeather.exe` (about 400 KB). It needs no Python, runtime installer or extra
DLLs: only Windows and Logitech LCD Manager.

![Onscreen!](https://github.com/Bassquake/Logitech-LCD-Weather/blob/main/assets/20261201_181857.jpg)

## Install

Download the zip from Releases, unzip it and run `Install.cmd` as administrator. Or copy `LCDWeather.exe` (as admin)
into
**C:\Program Files\Logitech\GamePanel Software\LCD Manager\Applets\\** and run it once with LCD Manager running.
LCD Manager lists it as "Weather" and starts it at login.

When replacing an older copy, stop the running `LCDWeather.exe` first (Task Manager), or Windows will not let you
overwrite it.

## Features

- Current conditions: temperature, description, feels-like, wind, humidity, chance of rain, sunrise and sunset
  (sunrise/sunset are not available from the Met Office source)
- 4-day outlook
- Next 8 hours: time, icon, temperature and chance of rain
- Any number of places, searched worldwide, with automatic cycling every 1s, 5s, 10s, 1m, 10m, 30m or 1hr
- Celsius with km/h, or Fahrenheit with mph
- Three weather sources

## Weather sources

| Source | API key | Refresh | Notes |
|---|---|---|---|
| BBC Weather (default) | none | 15 minutes | Uses the unofficial JSON endpoints behind bbc.co.uk/weather, which may change without notice |
| Open-Meteo | none | 15 minutes | [open-meteo.com](https://open-meteo.com), free for non-commercial use. Uses the UK Met Office model; set `open_meteo_model` to `best_match` in `config.json` outside the UK |
| Met Office | free [DataHub](https://datahub.metoffice.gov.uk) key | 30 minutes or more | Site-specific forecast API. Refreshes less often as places are added, to stay within the free 360 calls a day. **Not yet tested against the live API** |

## Using it on the LCD

| Button | Main screen | Settings screens |
|---|---|---|
| Up / Down | Switch between current conditions and the next 8 hours | Move the highlight |
| Left / Right | Previous / next place | Back / select |
| OK | Open Settings | Select (in Places, toggles a place on or off) |
| Cancel | | Back |
| Menu | Open Settings | Return to the main screen |

With two or more places, the header shows which one is on screen (`1/3`) and the applet moves to the next when the
cycle time is up.

## Configure

In LCD Manager select Weather and click **Configure...** (or run `LCDWeather.exe --configure`) to:

- choose the weather source and enter the Met Office API key
- add places (from the saved list or a worldwide search), reorder and remove them
- set the cycle time and units

The running applet picks up the saved settings automatically.

## Files

| File | Contents |
|---|---|
| `%APPDATA%\Weather\config.json` | Settings and places (name, GeoNames id, latitude, longitude). The Met Office key is stored here as plain text |
| `%LOCALAPPDATA%\Weather\weather.log` | Log; run with `--debug` to also log button presses |
| `%LOCALAPPDATA%\Weather\metoffice_daily.json` | Last Met Office daily response, for troubleshooting |

The Met Office key can also be supplied in the `MET_OFFICE_API_KEY` environment variable.

## Troubleshooting

**Nothing on the LCD.** Check that LCD Manager (`LCDMon.exe`) is running. The applet waits for it and logs
`connecting to LCD Manager failed ... retrying` until it appears.

**LCD Manager shows the wrong path for the applet.** It records the path of the exe that first registered. Stop the
applet, right-click Weather in LCD Manager > Remove, then start the copy in the `Applets` folder.

## Building (Windows)

Requirements: Visual Studio Build Tools with the C++ workload and Windows SDK, and LCD Manager installed (the build
takes the Logitech LCD SDK from the zip that ships with it).

```
cpp\build.cmd
```

The result is `cpp\build\LCDWeather.exe`. To make a release, then run

```
powershell -ExecutionPolicy Bypass -File cpp\package.ps1
```

which builds `cpp\dist\LCDWeather-v<ver>\` (the exe and `Install.cmd`) and a zip of it. The version number lives in
`cpp\version.h`.

| Source file | Purpose |
|---|---|
| `main.cpp` | Entry point and main loop |
| `app.cpp` | Screens, buttons, cycling and background fetching |
| `providers.cpp` | BBC, Open-Meteo and Met Office |
| `canvas.cpp` | Drawing (GDI+) |
| `configure.cpp`, `app.rc` | Configure dialog and resources |
| `lcd.cpp` | Logitech LCD SDK |
| `common.cpp`, `json.hpp` | Settings, logging, time and JSON |
| `platform_win.cpp` | Files and HTTPS (WinHTTP) |
| `icons.cpp`, `places.cpp` | Weather icons and place search |

## Linux

The same applet for x86_64 and arm64, running under the LCD Manager of
[3DxLinux](https://github.com/Bassquake/3DxLinux) (`3dxlinux-lcdmgr`) on the SpacePilot Pro. The screens, buttons, weather
sources and settings are as described above.

Requirements: 3DxLinux with `3dxlinux-lcdmgr` running, glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36 or
newer), libcurl, and GTK 3 for the Configure dialog. Any desktop distribution normally has the last two.

### Install

Unpack the archive for your machine and run the installer (no root needed):

```sh
tar -xzf LCDWeather-v1.0-linux-x86_64.tar.gz
./LCDWeather-v1.0-linux-x86_64/install.sh
```

It installs `~/.local/bin/lcdweather`, adds a "Weather LCD applet settings" menu entry and starts the applet, which
registers itself with the LCD Manager to start automatically. `install.sh uninstall` removes it.

Configure it from the LCD Manager (**Configure...**), the menu entry or `lcdweather --configure`. Settings are in
`~/.config/Weather/config.json` (same format as Windows) and the log in `~/.local/state/Weather/weather.log`.
`lcdweather --debug` also logs to the terminal.

### Building (Linux)

```sh
sudo apt install build-essential g++-aarch64-linux-gnu   # the second only for arm64 on an x64 machine
cd linux
make release     # linux/dist/LCDWeather-v<ver>-linux-{x86_64,aarch64}.tar.gz and SHA256SUMS
```

From Windows with WSL, run `linux\build.cmd`. No development libraries are needed: libcurl and GTK are loaded when
the applet runs.

| Source file (`linux/`) | Purpose |
|---|---|
| `main_linux.cpp` | Entry point and main loop |
| `lcd_linux.cpp`, `third_party/` | 3DxLinux's LCD applet library |
| `canvas_linux.cpp`, `font_data.cpp` | Drawing, with embedded DejaVu Sans Condensed (`tools/gen_font.py` regenerates it) |
| `platform_linux.cpp` | Files and HTTPS (libcurl) |
| `configure_gtk.cpp` | Configure dialog |

Everything else is shared with Windows, from `cpp/`.

