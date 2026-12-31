#!/bin/bash
# Into The Breach (gridcore) on 64-bit handhelds: the entry in the Ports list.
# The files are in the folder gridcore beside this script (platform/portmaster/
# putport.ps1 copies it). platform/onion/run.sh, there named "run", has the loop
# of menus and battles; this script only finds out what the device has.
#
# ROCKNIX (first device: GKD Pixel 2) needs nothing from PortMaster. On other
# systems PortMaster's control.txt gives the button table.
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here/gridcore" || exit 1
mkdir -p logs saves

grep -qi rocknix "${GRIDCORE_OS_RELEASE:-/etc/os-release}" 2>/dev/null && rocknix=1
if [ -z "$rocknix" ]; then
    for c in /opt/system/Tools/PortMaster /opt/tools/PortMaster "${XDG_DATA_HOME:-$HOME/.local/share}/PortMaster" /roms/ports/PortMaster; do
        [ -f "$c/control.txt" ] && controlfolder="$c" && break
    done
    if [ -n "$controlfolder" ]; then
        source "$controlfolder/control.txt"
        [ -f "$controlfolder/mod_${CFW_NAME}.txt" ] && source "$controlfolder/mod_${CFW_NAME}.txt"
        get_controls
        [ -n "$sdl_controllerconfig" ] && export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
    fi
elif [ -z "$SDL_GAMECONTROLLERCONFIG_FILE" ]; then
    for f in /storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt /usr/config/SDL-GameControllerDB/gamecontrollerdb.txt; do
        [ -f "$f" ] && export SDL_GAMECONTROLLERCONFIG_FILE="$f" && break
    done
fi

export GRIDCORE_VIEWER=./gridcore_viewer
export GRIDCORE_SETUP=./gridcore_setup
export GRIDCORE_FULLSCREEN=1
export GRIDCORE_SD=/nonexistent # no OnionOS parts
export GRIDCORE_MOTOR=auto
mkdir -p "$here/images"
export GRIDCORE_COVER="$here/images/$(basename "$0" .sh).png" # made by the first start (gamelist.xml names it)
sys="${GRIDCORE_SYS:-/sys/class}"
export GRIDCORE_BACKLIGHT=/nonexistent
for f in "$sys"/backlight/*/brightness; do [ -f "$f" ] && export GRIDCORE_BACKLIGHT="$f" && break; done
for f in "$sys"/power_supply/*/capacity; do [ -f "$f" ] && export GRIDCORE_BATTERY_FILE="$f" && break; done
chmod +x ./gridcore_viewer ./gridcore_screen ./gridcore_setup 2>/dev/null

# what the device is, for the first tests (logs/device.txt)
{
    date
    cat /etc/os-release /proc/device-tree/model 2>/dev/null | tr '\0' '\n'
    uname -a
    echo "backlight $GRIDCORE_BACKLIGHT: $(cat "$GRIDCORE_BACKLIGHT" 2>/dev/null) of $(cat "$(dirname "$GRIDCORE_BACKLIGHT")/max_brightness" 2>/dev/null)"
    echo "battery $GRIDCORE_BATTERY_FILE: $(cat "$GRIDCORE_BATTERY_FILE" 2>/dev/null)"
    echo "buttons table: $SDL_GAMECONTROLLERCONFIG_FILE"
    grep -E '^(N|H|B: (EV|FF|KEY))' /proc/bus/input/devices 2>/dev/null
    env | grep -E '^(SDL|XDG|WAYLAND|GRIDCORE|LD_)'
    for l in SDL2-2.0.so.0 c.so.6; do ls -lL /usr/lib/lib$l /usr/lib/aarch64-linux-gnu/lib$l 2>/dev/null; done
    ldd ./gridcore_viewer 2>&1 | head -20
} > logs/device.txt 2>&1

# one window for the menus and all battles: no black screen between two of them
# (session 91). 125: it has no window; each program then opens its own
rc=125
[ -x ./gridcore_screen ] && { ./gridcore_screen sh ./run play 2> logs/screen.txt; rc=$?; }
[ $rc -eq 125 ] && { sh ./run play; rc=$?; }
[ -n "$controlfolder" ] && command -v pm_finish > /dev/null && pm_finish
exit $rc
