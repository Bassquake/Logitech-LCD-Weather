# Builds a portable release: dist\LCDWeather-v<ver>\ and a zip of it.
#   LCDWeather.exe                launcher (LCD Manager registers this)
#   LCDWeather\                   everything it needs: scripts, lglcd_bridge.dll, Pillow, a Python runtime
#   Install.cmd                   copies both into LCD Manager's Applets folder (run as administrator)
# Run bridge\build.cmd first so LCDWeather.exe and lglcd_bridge.dll are current.
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $here

$ver = (Select-String -Path settings.py -Pattern "^VERSION\s*=\s*'([^']+)'").Matches[0].Groups[1].Value
$py = (& python -c "import sys; print(sys.base_prefix)").Trim()
$out = Join-Path $here "dist\LCDWeather-v$ver"
$app = Join-Path $out 'LCDWeather'
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force $app | Out-Null

# --- launcher and app files
Copy-Item LCDWeather.exe $out
Copy-Item weather.pyw, bbc.py, openmeteo.py, metoffice.py, icons.py, lcd.py, settings.py, configure.py, lglcd_bridge.dll $app
Copy-Item -Recurse lib $app
Get-ChildItem $app -Recurse -Directory -Filter __pycache__ | Remove-Item -Recurse -Force

# --- trimmed Python runtime (stdlib, extension modules, Tcl/Tk for the Configure dialog)
$rt = Join-Path $app 'python'
New-Item -ItemType Directory $rt | Out-Null
Copy-Item "$py\python3*.dll", "$py\vcruntime*.dll", "$py\LICENSE.txt" $rt
Copy-Item -Recurse "$py\DLLs" $rt
Get-ChildItem "$rt\DLLs" -Filter '_test*' | Remove-Item -Force
Copy-Item -Recurse "$py\tcl" $rt
Copy-Item -Recurse "$py\Lib" $rt
$lib = Join-Path $rt 'Lib'
foreach ($d in 'test', 'idlelib', 'turtledemo', 'ensurepip', 'site-packages', 'venv', 'pydoc_data', 'unittest', 'lib2to3') {
    Remove-Item -Recurse -Force (Join-Path $lib $d) -ErrorAction SilentlyContinue
}
Get-ChildItem $rt -Recurse -Directory -Filter __pycache__ | Remove-Item -Recurse -Force
Get-ChildItem $rt\tcl -Recurse -Directory | Where-Object { $_.Name -in 'demos', 'msgs' -and $_.FullName -match 'tk|tcl' } | Out-Null

@'
@echo off
rem Copies Weather into LCD Manager's Applets folder. Right-click > Run as administrator.
set "DEST=C:\Program Files\Logitech\GamePanel Software\LCD Manager\Applets"
taskkill /f /im LCDWeather.exe >nul 2>&1
timeout /t 3 /nobreak >nul
copy /y "%~dp0LCDWeather.exe" "%DEST%\" || goto :fail
xcopy /e /i /y /q "%~dp0LCDWeather" "%DEST%\LCDWeather" || goto :fail
echo Installed. Restart LCD Manager (or start "%DEST%\LCDWeather.exe").
pause
exit /b 0
:fail
echo Copy failed - run this as administrator.
pause
exit /b 1
'@ | Set-Content -Encoding ascii (Join-Path $out 'Install.cmd')

$zip = "dist\LCDWeather-v$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $out -DestinationPath $zip
"{0:N1} MB unpacked, {1:N1} MB zip -> {2}" -f ((Get-ChildItem $out -Recurse | Measure-Object Length -Sum).Sum / 1MB), ((Get-Item $zip).Length / 1MB), $zip
