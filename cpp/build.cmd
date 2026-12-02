@echo off
rem Builds build\LCDWeather.exe (x64, C runtime linked statically) with Visual Studio Build Tools.
rem The Logitech LCD SDK comes from LCD Manager's own SDK zip.
setlocal
set "HERE=%~dp0"
set "SDKZIP=C:\Program Files\Logitech\GamePanel Software\LCD Manager\SDK\LCDSDK_3.06.109.zip"
set "SDK=%HERE%sdk\LCDSDK"

if not exist "%SDK%\Src\lglcd.h" (
    powershell -NoProfile -Command "Expand-Archive -Force '%SDKZIP%' '%HERE%sdk'" || exit /b 1
)

set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
for /f "usebackq delims=" %%i in (`vswhere.exe -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul || exit /b 1

pushd "%HERE%"
if not exist build mkdir build
rc /nologo /fo build\app.res app.rc || (popd & exit /b 1)
cl /nologo /std:c++17 /O2 /MT /EHsc /W3 /utf-8 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I"%SDK%\Src" /Fobuild\ ^
   main.cpp app.cpp canvas.cpp common.cpp configure.cpp icons.cpp lcd.cpp places.cpp platform_win.cpp providers.cpp ^
   build\app.res ^
   /Fe:build\LCDWeather.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:NO "%SDK%\Lib\x64\lglcd.lib" ^
   user32.lib advapi32.lib ole32.lib gdi32.lib gdiplus.lib winhttp.lib shell32.lib comctl32.lib || (popd & exit /b 1)
del /q build\*.obj build\app.res
popd
echo Built %HERE%build\LCDWeather.exe
