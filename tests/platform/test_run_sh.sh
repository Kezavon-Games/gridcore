#!/bin/sh
# run.sh with a pretend program: which starts leave the main menu out (resume.on).
# Usage: test_run_sh.sh RUN_SH NEW_FOLDER
set -e
mkdir -p "$2/pack/game/scripts" "$2/saves"
cp "$1" "$2/run.sh"
cd "$2"
rm -rf Roms .tmp_update # of the last run
: > pack/campaign.on
cat > gridcore_viewer_sdl12 <<'P'
#!/bin/sh
case " $* " in *" --menu "*) m=menu ;; *) m=direct ;; esac
case " $* " in *" --screens "*) s=screens ;; *) s=battle ;; esac
echo "$s,$m,$(cat saves/resume.now 2>/dev/null)" >> calls.txt
read rc < rc.txt
sed 1d rc.txt > rc2.txt && mv -f rc2.txt rc.txt
exit $rc
P
chmod +x gridcore_viewer_sdl12
bad=0
t() { # exit codes, wanted calls, what
    : > calls.txt
    printf "$1" > rc.txt
    GRIDCORE_SD="$PWD" sh ./run.sh play > /dev/null 2>&1 || true
    got=$(tr '\n' ' ' < calls.txt)
    [ "$got" = "$2" ] || { echo "$3: got '$got', want '$2'"; bad=1; }
}
echo x > saves/campaign.lua
rm -f saves/resume.on saves/resume.now
t '0\n' 'screens,menu, ' "no mark"
echo "shop 0" > saves/resume.on
t '12\n10\n0\n' 'screens,direct,shop 0 battle,direct,shop 0 screens,direct, ' "a mark, a battle, the screens"
echo "play 0" > saves/resume.on
t '11\n0\n' 'screens,direct,play 0 screens,menu, ' "a mark, then Main Menu"
echo "play 0" > saves/resume.on
t '1\n' 'screens,direct,play 0 ' "a start that fails"
t '0\n' 'screens,menu, ' "the start after it"
rm -f saves/campaign.lua
echo "play 0" > saves/resume.on
t '0\n' 'screens,menu, ' "a mark without a campaign"
# the screen's mode: set once before the first program when it is not 640x480 with two or three pages
mkdir -p .tmp_update/bin
cat > .tmp_update/bin/fbmode <<'P'
#!/bin/sh
if [ "$1" = --probe ]; then cat mode.txt; exit 0; fi
echo "fbmode $1 $2 $3" >> calls.txt
echo "$1 virtual 640x960 bpp 32 line_length 2560 pages 2" > mode.txt
P
chmod +x .tmp_update/bin/fbmode
echo x > saves/campaign.lua
set_once='fbmode 640x480 --pages 2 '
echo "752x560 virtual 752x1120 bpp 32 line_length 3008 pages 2" > mode.txt
t '12\n10\n0\n' "${set_once}screens,menu, battle,direct, screens,direct, " "from the game switcher"
echo "640x480 virtual 640x480 bpp 32 line_length 2560 pages 1" > mode.txt
t '0\n' "${set_once}screens,menu, " "one page"
echo "640x480 virtual 640x1440 bpp 32 line_length 2560 pages 3" > mode.txt
t '0\n' 'screens,menu, ' "from the main menu"
# a long log is put aside, a short one stays
head -c 4200000 /dev/zero > logs/play.log
t '0\n' 'screens,menu, ' "a long log"
[ -f logs/play.old.log ] && [ ! -s logs/play.log ] || { echo "the long log is still there"; bad=1; }
echo short > logs/play.log
t '0\n' 'screens,menu, ' "a short log"
grep -q short logs/play.log || { echo "the short log is gone"; bad=1; }
# the screen that a killed program left dark, and its motor
export GRIDCORE_DIM_NOTE="$2/dim_note" GRIDCORE_BACKLIGHT="$2/duty" GRIDCORE_MOTOR="$2/motor"
mkdir -p motor
echo 0 > motor/value
echo 30 > duty
echo "100 30" > dim_note
t '1\n' 'screens,menu, ' "a dark screen is left"
[ "`cat duty`" = 100 ] && [ ! -f dim_note ] && [ "`cat motor/value`" = 1 ] || { echo "the screen is still dark, or the motor is on"; bad=1; }
echo 50 > duty
echo "100 30" > dim_note
t '1\n' 'screens,menu, ' "the system set the brightness since"
[ "`cat duty`" = 50 ] && [ ! -f dim_note ] || { echo "the system's brightness is gone"; bad=1; }
# the first start (platform/main_setup.c): it runs before the game, and the game only after it
cat > gridcore_setup_sdl12 <<'P'
#!/bin/sh
echo "setup $*" >> calls.txt
echo "$GRIDCORE_COVER" > cover.txt
[ -f "$GRIDCORE_AWAKE" ] && echo awake >> calls.txt
exit `cat setup_rc.txt`
P
chmod +x gridcore_setup_sdl12
export GRIDCORE_AWAKE="$PWD/stay_awake" # the system's switch-off after minutes without a button waits
rm -f stay_awake
echo 1 > setup_rc.txt
t '0\n' 'setup . pack ./gridcore_viewer_sdl12 saves/settings.txt awake ' "a file of the game is missing"
echo 0 > setup_rc.txt
t '0\n' 'setup . pack ./gridcore_viewer_sdl12 saves/settings.txt awake screens,menu, ' "the first start is done"
[ ! -f stay_awake ] || { echo "the system's switch-off is still held"; bad=1; }
: > stay_awake
t '0\n' 'setup . pack ./gridcore_viewer_sdl12 saves/settings.txt awake screens,menu, ' "another program holds it"
[ -f stay_awake ] || { echo "another program's flag is gone"; bad=1; }
[ -z "`cat cover.txt`" ] || { echo "a picture without a Ports folder"; bad=1; }
# the picture for the Ports list has the name of the entry that was started
mkdir -p Roms/PORTS
t '0\n' 'setup . pack ./gridcore_viewer_sdl12 saves/settings.txt awake screens,menu, ' "a Ports folder"
[ "`cat cover.txt`" = "$PWD/Roms/PORTS/Imgs/Into The Breach.png" ] && [ -d Roms/PORTS/Imgs ] || { echo "the picture's place: `cat cover.txt`"; bad=1; }
echo 'cd "/mnt/SDCARD/Emu/PORTS"; ./launch.sh "/mnt/SDCARD/Roms/PORTS/Shortcuts/My Game 2.port"' > .tmp_update/cmd_to_run.sh
t '0\n' 'setup . pack ./gridcore_viewer_sdl12 saves/settings.txt awake screens,menu, ' "another name"
[ "`cat cover.txt`" = "$PWD/Roms/PORTS/Imgs/My Game 2.png" ] || { echo "the picture's place: `cat cover.txt`"; bad=1; }
rm -f gridcore_setup_sdl12 .tmp_update/cmd_to_run.sh
sed -i 's/^read rc/echo "$*" > args.txt; read rc/' gridcore_viewer_sdl12
echo "./Into the Breach" > pack/game_dir.txt
t '0\n' 'screens,menu, ' "the game's folder by its name"
grep -q -- "--game @pack/game_dir.txt " args.txt || { echo "not the player's folder: `cat args.txt`"; bad=1; }
rm -f pack/game_dir.txt
[ $bad = 0 ] && echo "run.sh: passed"
exit $bad
