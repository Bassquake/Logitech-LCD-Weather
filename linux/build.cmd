@echo off
rem Builds the Linux releases (x86_64 and arm64) from Windows, using WSL.
rem In WSL it needs: sudo apt install build-essential g++-aarch64-linux-gnu
setlocal
pushd "%~dp0"
wsl.exe -e make release || (popd & exit /b 1)
popd
echo Releases are in %~dp0dist
