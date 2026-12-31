#!/bin/sh
# The start script of the 64-bit handhelds with a pretend program and device.
# Usage: test_portmaster.sh SOURCE_FOLDER NEW_FOLDER
set -e
rm -rf "$2"
g="$2/ports/gridcore"
mkdir -p "$g/pack/game/scripts" "$2/sys/backlight/bl" "$2/sys/power_supply/rk817-battery"
cp "$1/platform/portmaster/Into The Breach.sh" "$2/ports/"
cp "$1/platform/onion/run.sh" "$g/run"
: > "$g/pack/campaign.on"
echo 200 > "$2/sys/backlight/bl/brightness"
echo 255 > "$2/sys/backlight/bl/max_brightness"
echo 77 > "$2/sys/power_supply/rk817-battery/capacity"
echo 'NAME="ROCKNIX"' > "$2/os-release"
cat > "$g/gridcore_viewer" <<'P'
#!/bin/sh
case " $* " in *" --menu "*) m=menu ;; *) m=direct ;; esac
case " $* " in *" --screens "*) s=screens ;; *) s=battle ;; esac
echo "$s,$m,$GRIDCORE_FULLSCREEN,$GRIDCORE_MOTOR,$(cat "$GRIDCORE_BACKLIGHT"),$(cat "$GRIDCORE_BATTERY_FILE")" >> calls.txt
echo 60 > "$GRIDCORE_BACKLIGHT"; echo "200 60" > "$GRIDCORE_DIM_NOTE" # as if killed while dark
[ -s rc.txt ] || exit 0
read rc < rc.txt; sed 1d rc.txt > rc2.txt; mv -f rc2.txt rc.txt
[ "$s" = battle ] && echo 200 > "$GRIDCORE_BACKLIGHT"
exit $rc
P
printf '12\n10\n0\n' > "$g/rc.txt"
export GRIDCORE_OS_RELEASE="$2/os-release" GRIDCORE_SYS="$2/sys" GRIDCORE_DIM_NOTE="$2/note"
cd /
bash "$2/ports/Into The Breach.sh"
got=$(tr '\n' ' ' < "$g/calls.txt")
want='screens,menu,1,auto,200,77 battle,direct,1,auto,60,77 screens,menu,1,auto,200,77 '
[ "$got" = "$want" ] || { echo "got '$got', want '$want'"; exit 1; }
[ "$(cat "$2/sys/backlight/bl/brightness")" = 200 ] || { echo "the screen stays dark"; exit 1; }
grep -q "battery .*: 77" "$g/logs/device.txt" || { echo "no device report"; exit 1; }
# with the window's program the launcher runs inside it; one without a window (125) is left out
cat > "$g/gridcore_screen" <<'P'
#!/bin/sh
echo "window $*" >> calls.txt
[ -f nowindow ] && exit 125
GRIDCORE_SCREEN=x "$@"
P
for no in 0 1; do
    : > "$g/calls.txt"; rm -f "$g/rc.txt"
    [ $no = 1 ] && : > "$g/nowindow"
    bash "$2/ports/Into The Breach.sh"
    got=$(tr '\n' ' ' < "$g/calls.txt")
    want='window sh ./run play screens,menu,1,auto,200,77 '
    [ "$got" = "$want" ] || { echo "window ($no): got '$got', want '$want'"; exit 1; }
done
echo "portmaster: passed"
