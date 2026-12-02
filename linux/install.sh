#!/bin/sh
# Installs the Weather LCD applet for the current user (no root needed) and starts it, which registers
# it with 3DxLinux's LCD Manager. Run from the unpacked release folder.
#   ./install.sh             install / upgrade
#   ./install.sh uninstall   remove (settings are kept)
set -e
here=$(cd "$(dirname "$0")" && pwd)
bin="$HOME/.local/bin"
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"

pkill -x -u "$(id -u)" lcdweather 2>/dev/null && sleep 1 || true

if [ "$1" = uninstall ]; then
	rm -f "$bin/lcdweather" "$apps/lcdweather.desktop"
	echo "Removed. Settings remain in ${XDG_CONFIG_HOME:-$HOME/.config}/Weather."
	echo "Remove \"Weather\" from the LCD Manager's Programs list if it is still shown."
	exit 0
fi

mkdir -p "$bin" "$apps"
install -m 755 "$here/lcdweather" "$bin/lcdweather"
sed "s#@BIN@#$bin#" "$here/lcdweather.desktop" > "$apps/lcdweather.desktop"
nohup "$bin/lcdweather" >/dev/null 2>&1 &
echo "Installed $bin/lcdweather and started it."
if ! pgrep -u "$(id -u)" -f 3dxlinux-lcdmgr >/dev/null 2>&1; then
	echo "3dxlinux-lcdmgr is not running; start it with:"
	echo "  systemctl --user enable --now 3dxlinux-lcdmgr"
fi
