@echo off
rem Installs dependencies and writes %APPDATA%\Weather\Weather.ini, which tells Weather.exe
rem (wherever it is copied, e.g. LCD Manager's Applets folder) where Python and the script are.
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%h in (`python -c "import sys; print(sys.base_prefix)"`) do set "PYHOME=%%h"
if not defined PYHOME (echo python not found on PATH & exit /b 1)
python -m pip install -U --target "%~dp0lib" pillow || exit /b 1
if not exist "%APPDATA%\Weather" mkdir "%APPDATA%\Weather"
(echo [python]& echo home=%PYHOME%& echo script=%~dp0weather.pyw)> "%APPDATA%\Weather\Weather.ini"
type "%APPDATA%\Weather\Weather.ini"
