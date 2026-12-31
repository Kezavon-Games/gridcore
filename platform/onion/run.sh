#!/bin/sh
# gridcore launcher on the Miyoo (OnionOS), G7 step 4. Called by a shortcut
# through /mnt/SDCARD/Emu/PORTS/launch_standalone.sh from this folder.
# Usage: run.sh view|play|reward|shop|hangar|secured|final|demo|perf|keylog|batch
# play (G7 step 6): the viewer with --own-enemies: the play turn starts at once
# (the first player turn); End Turn runs our enemy phase (no spawns yet), up to the
# mission end.
# batch:
# 40 s in which the tester presses buttons (input response from the poll to the
# screen update, key log), then perf for 60 s (frame time, memory, load time).
# 2026-11-04: the first batch (perf first) logged no key in its input phase;
# input now comes first, and both phases log keys and their start times.
# Files: pack/islands.pak (all tile sets; before session 93: pack/island_TILESET.pak) and pack/mission.replay (made by the user with
# tools/convert), pack/tileset.txt (the tile set name), logs/ (output).
mydir=`pwd`
mode="$1"
out="$mydir/logs"
# the program: another one on the handhelds that start this file from
# platform/portmaster (their parts below find their own files, or do nothing)
viewer=${GRIDCORE_VIEWER:-./gridcore_viewer_sdl12}
mkdir -p "$out"
sd=${GRIDCORE_SD:-/mnt/SDCARD}
tiles=`cat "$mydir/pack/tileset.txt" 2>/dev/null || echo grass`

{
    echo "== $(date) mode=$mode tiles=$tiles"
    cat /proc/cpuinfo | grep -iE 'model name|hardware|revision'
    echo "governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor)"
    echo "cpu freq kHz: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq)"
    grep -E 'MemTotal|MemAvailable' /proc/meminfo
} > "$out/env_$mode.txt" 2>&1

# the screen's mode (tester 2026-12-28: "still got the static/tearing screen when
# using the quick menu"). On a Miyoo with the 752 x 560 panel the game switcher
# leaves that mode, and RedOnion 4.6.1 starts a port in it. SDL then changed it to
# 640 x 480 with one page, over the old pixels, and back at each program's end
# (two times for each battle). So: 640 x 480 with two pages before the first
# program, with the system's own tool and options (runtime.sh, launch_kids);
# nothing changes it after that, and the switcher sets its own mode again
screen_mode() {
    fbm="$sd/.tmp_update/bin/fbmode"
    [ -x "$fbm" ] || return 0
    now=`"$fbm" --probe 2>/dev/null`
    echo "screen mode: $now" >> "$out/env_$mode.txt"
    case "$now" in
        "640x480 virtual 640x960 bpp 32 "*|"640x480 virtual 640x1440 bpp 32 "*) return 0 ;;
    esac
    "$fbm" 640x480 --pages 2 --preclear --no-clear --linger 150 --timeout 500 >> "$out/env_$mode.txt" 2>&1 ||
        fbset -g 640 480 640 960 32 >> "$out/env_$mode.txt" 2>&1
    killall -SIGUSR1 batmon keymon 2>/dev/null # the system's notify_resolution_change
    now=`"$fbm" --probe 2>/dev/null`
    echo "screen mode now: $now" >> "$out/env_$mode.txt"
}
screen_mode

# the power draw (2026-12-24): the battery, the time at each clock speed and
# the governor's settings, before and after a game (nothing is changed)
power_state() {
    c=/sys/devices/system/cpu
    {
        echo "-- $1: $(date), up $(cut -d' ' -f1 /proc/uptime) s, battery $(cat /tmp/percBat 2>/dev/null)"
        for f in $c/online $c/cpu0/cpufreq/scaling_governor $c/cpu0/cpufreq/scaling_available_frequencies \
                 $c/cpu0/cpufreq/scaling_min_freq $c/cpu0/cpufreq/scaling_max_freq $c/cpu0/cpufreq/stats/time_in_state \
                 $c/cpufreq/ondemand/* $c/cpu0/cpufreq/ondemand/* /sys/class/regulator/*/microvolts \
                 $c/cpufreq/scaling_voltage /sys/devices/virtual/mstar/msys/TEMP_R \
                 /sys/class/pwm/pwmchip0/pwm0/period /sys/class/pwm/pwmchip0/pwm0/duty_cycle; do
            [ -f "$f" ] && echo "$f: $(tr '\n' ';' < "$f" 2>/dev/null)"
        done
        head -1 /proc/stat
    } >> "$out/power_$mode.txt" 2>&1
}
[ "$mode" = play ] && : > "$out/power_$mode.txt" && power_state start

# play.log grows with each game (14 MB after some weeks): from 4 MB on it is put
# aside, one older file stays
if [ -f "$out/play.log" ] && [ "`wc -c < "$out/play.log"`" -gt 4194304 ]; then
    mv -f "$out/play.log" "$out/play.old.log"
fi
# every picture and no wait on the buttons, if a press should ever come late or
# the board look uneven (session 87, gp_wake.h)
[ -f "$mydir/pack/no_calm.on" ] && export GRIDCORE_NO_CALM=1 GRIDCORE_NO_WAKE=1

# the picture that the game switcher (Menu) shows for this game: the program
# writes it when it ends (gp_shot.h). The switcher's number comes from the path in
# the recent games list; cmd_to_run.sh has the resolved path (RedOnion 4.6.1)
port=`sed -n 's/.*"\([^"]*\.port\)"[^"]*$/\1/p' "$sd/.tmp_update/cmd_to_run.sh" 2>/dev/null | tail -n 1`
port="${port##*/}"
[ -n "$port" ] || port="Into The Breach.port"
if [ "$mode" = play ] && [ -d "$sd/Saves/CurrentProfile/romScreens" ]; then
    rom=`cat "$sd/Roms/recentlist.json" "$sd/Roms/recentlist-hidden.json" 2>/dev/null | grep -F "/$port\"" |
        sed -n 's/.*"rompath":"\([^"]*\)".*/\1/p' | head -n 1`
    [ -n "$rom" ] || rom="/mnt/SDCARD/Emu/PORTS/../../Roms/PORTS/Shortcuts/$port"
    # one page as before, if the screen should stay black (gp_page.h)
    [ -f "$mydir/pack/one_page.on" ] && export GRIDCORE_ONE_PAGE=1
    export GRIDCORE_SHOT_DIR="$sd/Saves/CurrentProfile/romScreens" GRIDCORE_SHOT_ROM="$rom"
fi

# the first start (platform/main_setup.c): the port's files from the player's own copy
# of the game in this folder; a language chosen later: its previews. Nothing to do: it
# ends at once. 1: a file is missing (its page said which); 3: left with Menu
setup=${GRIDCORE_SETUP:-./gridcore_setup_sdl12}
# the picture beside the name in the Ports list (Emu/PORTS/config.json: imgpath): the
# setup program makes it from the player's files if there is none
if [ -z "$GRIDCORE_COVER" ] && [ -d "$sd/Roms/PORTS" ]; then
    mkdir -p "$sd/Roms/PORTS/Imgs"
    export GRIDCORE_COVER="$sd/Roms/PORTS/Imgs/${port%.port}.png"
fi
if [ "$mode" = play ] && [ -x "$setup" ]; then
    mkdir -p pack
    # OnionOS switches off after some minutes without a button (keymon; tester 2026-12-30: off
    # during the first start, which takes longer): this flag of the system stops that
    awake=${GRIDCORE_AWAKE:-/tmp/stay_awake}
    [ -e "$awake" ] && awake=
    [ -z "$awake" ] || touch "$awake"
    $setup . pack "$viewer" saves/settings.txt >> "$out/setup.txt" 2>&1
    rc=$?
    [ -z "$awake" ] || rm -f "$awake"
    [ $rc -eq 0 ] || exit 1
fi
gd=pack/game
[ -f pack/game_dir.txt ] && gd=@pack/game_dir.txt

# the picture pack for the tile set $mt (none: the first one, $tiles)
pick_pack() {
    mpak=pack/islands.pak
    if [ -f "$mpak" ]; then
        [ -n "$mt" ] || mt="$tiles"
        return
    fi
    mpak=pack/island.pak
    [ -n "$mt" ] && [ -f "pack/island_$mt.pak" ] && mpak="pack/island_$mt.pak"
    [ "$mpak" = pack/island.pak ] && mt="$tiles"
}
mt="$tiles"
pick_pack
first_pack=$mpak
app="$viewer $first_pack pack/mission.replay $tiles"
# the options after the tile set name, for another mission file (play mode)
app_tail=""
# the player turn needs the game's scripts (copied by stage.sh)
[ -d pack/game/scripts ] || [ -f pack/game_dir.txt ] && app="$app --game $gd --api pack/engine_api.txt" && app_tail="$app_tail --game $gd --api pack/engine_api.txt"
# the compiled scripts and the parsed dialog files (2026-11-14): made on the
# first start, read at the next ones (the first start is not faster)
[ "$app_tail" ] && mkdir -p pack/cache && app="$app --cache pack/cache" && app_tail="$app_tail --cache pack/cache"
# music (G7 step 6c): an OGG file converted from the user's install
[ -f pack/music.ogg ] && app="$app --music pack/music.ogg" && app_tail="$app_tail --music pack/music.ogg"
# the campaign's music (tools/convert/sound_map.py --music-dir pack/music)
[ -f pack/music/index.txt ] && app_tail="$app_tail --music-dir pack/music"
# M4: the sound effects (tools/convert/sound_map.py --pack pack/sfx.pak)
[ -f pack/sfx.pak ] && app="$app --sfx pack/sfx.pak" && app_tail="$app_tail --sfx pack/sfx.pak"
case "$mode" in
    view)   $app --log "$out/view.log" > "$out/stdout_view.txt" 2>&1 ;;
    # the power-off save (2026-11-13): the session is written at each player
    # turn start and read at the next start (saves/)
    # missions (2026-11-14): with pack/missions/*.replay, CONTINUE on the
    # mission end panel ends the program with exit code 10 and the next
    # mission starts; saves/mission_index keeps the place (also over a
    # power off). Without that folder: pack/mission.replay again and again.
    play)   mkdir -p saves
            # NAME@TILESET.fresh (2026-11-15, an empty file): the mission kind of
            # the name starts with no recording (viewer --fresh). Its seed stays
            # in saves/fresh_seed until the mission ends, so a restart and a
            # power-off save get the same board.
            nm=`ls pack/missions/ 2>/dev/null | grep -c -E '\.(replay|fresh)$'`
            # the campaign (M2, 2026-11-20): with pack/campaign.on, the
            # missions follow the campaign in saves/campaign.lua (a new one
            # when it is missing: after a game over or the victory). The
            # viewer writes the next battle's tile set to saves/campaign_tiles.
            if [ -f pack/campaign.on ]; then
                # the last runs' logs stay (2026-12-10: a quit after the 4th island could
                # not be traced: each start emptied the log)
                for k in 7 6 5 4 3 2 1; do [ -f "$out/stdout_play.$k.txt" ] && mv -f "$out/stdout_play.$k.txt" "$out/stdout_play.$((k + 1)).txt"; done
                [ -f "$out/stdout_play.txt" ] && mv -f "$out/stdout_play.txt" "$out/stdout_play.1.txt"
                : > "$out/stdout_play.txt"
                menu=--menu
                first=1
                while :; do
                    # the player's profile (2026-12-26): its folder is saves/ or
                    # saves/p2 to p6; the menu writes the choice and ends with 11
                    pf=`cat saves/profile.txt 2>/dev/null`
                    sv=saves
                    case "$pf" in p[2-6]) [ -d "saves/$pf" ] && sv="saves/$pf" ;; esac
                    # back to the screen that the app ended on, without the main menu
                    #. The
                    # new name: a start that fails goes to the main menu the next time
                    rm -f "$sv/resume.now"
                    if [ -n "$first" ] && [ -f "$sv/resume.on" ] && [ -f "$sv/campaign.lua" ]; then
                        mv -f "$sv/resume.on" "$sv/resume.now" && menu=
                    fi
                    rm -f "$sv/resume.on"
                    first=
                    # the campaign's screens (island end: reward, shop, next
                    # island; the island map): exit code 12 when a battle is
                    # chosen (nothing to show after a restart: 12 at once)
                    mt=`cat "$sv/campaign_tiles" 2>/dev/null`
                    pick_pack
                    $viewer "$mpak" - "$mt" $app_tail --campaign $sv/campaign.lua --screens $menu \
                        >> "$out/stdout_play.txt" 2>&1
                    rc=$?
                    sync # the card's writes complete
                    # 11: Main Menu or Abandon Timeline in the pause menu: the main menu again
                    if [ $rc -eq 11 ]; then menu=--menu; continue; fi
                    [ $rc -eq 12 ] || break
                    menu=
                    mt=`cat "$sv/campaign_tiles" 2>/dev/null`
                    pick_pack
                    echo "== campaign battle ($mt)" >> "$out/stdout_play.txt"
                    $viewer "$mpak" - "$mt" $app_tail --campaign $sv/campaign.lua --own-enemies --continue-exit \
                        --session $sv/battle.session --log "$out/play.log" >> "$out/stdout_play.txt" 2>&1
                    rc=$?
                    sync # the card's writes complete
                    [ $rc -eq 10 ] || [ $rc -eq 11 ] || break
                    [ $rc -eq 11 ] && echo "== game over: the main menu" >> "$out/stdout_play.txt" && menu=--menu
                    [ -f $sv/campaign.lua ] || menu=--menu
                done
            elif [ "$nm" -gt 0 ]; then
                mi=`cat saves/mission_index 2>/dev/null`
                case "$mi" in ''|*[!0-9]*) mi=0 ;; esac
                # the last runs' logs stay (2026-12-10: a quit after the 4th island could
                # not be traced: each start emptied the log)
                for k in 7 6 5 4 3 2 1; do [ -f "$out/stdout_play.$k.txt" ] && mv -f "$out/stdout_play.$k.txt" "$out/stdout_play.$((k + 1)).txt"; done
                [ -f "$out/stdout_play.txt" ] && mv -f "$out/stdout_play.txt" "$out/stdout_play.1.txt"
                : > "$out/stdout_play.txt"
                while :; do
                    mi=`expr $mi % $nm`
                    echo "$mi" > saves/mission_index
                    mn=`expr $mi + 1`
                    mf=pack/missions/`ls pack/missions/ | grep -E '\.(replay|fresh)$' | sed -n "${mn}p"`
                    # NAME@TILESET.replay: the island's tile set (from the game's
                    # corporation tables, put in the name when the mission was
                    # staged)
                    mt=`echo "$mf" | sed -n 's/.*@\([a-z]*\)\.[a-z]*$/\1/p'`
                    pick_pack
                    echo "== mission $mi: $mf ($mt)" >> "$out/stdout_play.txt"
                    fresh=""
                    case "$mf" in *.fresh)
                        mk=`echo "$mf" | sed -n 's/.*\(Mission_[A-Za-z_]*\)@.*/\1/p'`
                        sd=`cat saves/fresh_seed 2>/dev/null`
                        case "$sd" in ''|*[!0-9]*) sd=`od -An -N3 -tu4 /dev/urandom 2>/dev/null | tr -d ' '` ;; esac
                        case "$sd" in ''|0|*[!0-9]*) sd=`date +%s` ;; esac
                        echo "$sd" > saves/fresh_seed
                        fresh="--fresh $mk --fresh-seed $sd"
                        mf=- ;;
                    esac
                    $viewer "$mpak" "$mf" "$mt" $app_tail $fresh --own-enemies --continue-exit --session saves/battle.session \
                        --log "$out/play.log" >> "$out/stdout_play.txt" 2>&1
                    rc=$?
                    sync # the card's writes complete
                    # 11: A after a game over (tester 2026-11-17: go on to the
                    # next mission with a new board, for now)
                    [ $rc -eq 10 ] || [ $rc -eq 11 ] || break
                    [ $rc -eq 11 ] && echo "== game over: next mission" >> "$out/stdout_play.txt"
                    rm -f saves/fresh_seed
                    mi=`expr $mi + 1`
                    echo "$mi" > saves/mission_index
                done
            else
                $app --own-enemies --session saves/battle.session --log "$out/play.log" > "$out/stdout_play.txt" 2>&1
            fi ;;
    # reward, shop, hangar: a new test campaign at its
    # first island's end, straight to that screen (saves/jump.lua; the
    # player's own campaign is not touched)
    reward|shop|hangar)
            mkdir -p saves
            $viewer $first_pack - "$tiles" $app_tail --campaign saves/jump.lua --jump "$mode" \
                > "$out/stdout_jump.txt" 2>&1 ;;
    # secured: a
    # new test campaign on its first island's map (saves/jump/, its own folder: the
    # player's own campaign is not touched): a region's preview with its
    # board, then the battle, won at the first player turn
    # (GRIDCORE_END_TEST), then Region Secured and the map again
    secured)
            mkdir -p saves/jump
            rm -f saves/jump/*
            : > "$out/stdout_jump.txt"
            jump="--jump map"
            while :; do
                mt=`cat saves/jump/campaign_tiles 2>/dev/null`
                pick_pack
                $viewer "$mpak" - "$mt" $app_tail --campaign saves/jump/map.lua --screens $jump \
                    >> "$out/stdout_jump.txt" 2>&1
                rc=$?
                jump=
                sync
                [ $rc -eq 12 ] || break
                mt=`cat saves/jump/campaign_tiles 2>/dev/null`
                pick_pack
                GRIDCORE_END_TEST=1 $viewer "$mpak" - "$mt" $app_tail --campaign saves/jump/map.lua --own-enemies \
                    --continue-exit --session saves/jump/battle.session >> "$out/stdout_jump.txt" 2>&1
                rc=$?
                rm -f saves/jump/battle.session
                sync
                [ $rc -eq 10 ] || break
            done ;;
    # final (tester 2026-12-10: "the jump to final battle ... a separate app
    # like gridcore secured"): a new test campaign with the four islands
    # secured (saves/jump_final/, its own folder: the player's campaign is
    # not touched), then the final battle's phases as in play
    final)
            mkdir -p saves/jump_final
            rm -f saves/jump_final/*
            : > "$out/stdout_final.txt"
            jump="--jump final"
            while :; do
                mt=`cat saves/jump_final/campaign_tiles 2>/dev/null`
                pick_pack
                $viewer "$mpak" - "$mt" $app_tail --campaign saves/jump_final/campaign.lua --screens $jump \
                    >> "$out/stdout_final.txt" 2>&1
                rc=$?
                jump=
                sync
                [ $rc -eq 12 ] || break
                mt=`cat saves/jump_final/campaign_tiles 2>/dev/null`
                pick_pack
                echo "== final battle ($mt)" >> "$out/stdout_final.txt"
                $viewer "$mpak" - "$mt" $app_tail --campaign saves/jump_final/campaign.lua --own-enemies \
                    --continue-exit --session saves/jump_final/battle.session >> "$out/stdout_final.txt" 2>&1
                rc=$?
                sync
                echo "== battle exit $rc" >> "$out/stdout_final.txt"
                [ $rc -eq 10 ] || [ $rc -eq 11 ] || break
                [ -f saves/jump_final/campaign.lua ] || break
            done ;;
    # demo (2026-11-07): a recorded game replayed by our engine with its
    # animations, on the recorded schedule (pack/demo.*: tools/vm/compare.py)
    demo)   $viewer $first_pack pack/demo.replay "$tiles" --game pack/game \
                --api pack/engine_api.txt --anim-replay pack/demo.sched --resync \
                $([ -f pack/music.ogg ] && echo --music pack/music.ogg) \
                --log "$out/demo.log" > "$out/stdout_demo.txt" 2>&1 ;;
    perf)   $app --autoplay 500 --seconds 60 --log "$out/perf.log" > "$out/stdout_perf.txt" 2>&1 ;;
    keylog) $app --keylog --seconds 40 > "$out/keylog.txt" 2>&1 ;;
    batch)  echo "input start: $(date)" >> "$out/env_$mode.txt"
            $app --keylog --seconds 40 --log "$out/batch_input.log" > "$out/stdout_batch_input.txt" 2>&1
            echo "input exit code: $?" >> "$out/env_$mode.txt"
            echo "perf start: $(date)" >> "$out/env_$mode.txt"
            $app --keylog --autoplay 500 --seconds 60 --log "$out/batch_perf.log" > "$out/stdout_batch_perf.txt" 2>&1 ;;
    *)      echo "unknown mode: $mode" >> "$out/env_$mode.txt" ;;
esac
echo "exit code: $?" >> "$out/env_$mode.txt"
[ "$mode" = play ] && power_state end
# a program that was killed can leave the screen dark or the motor on (session 88;
# gp_dim.h: the note holds the brightness before and the dark one)
note=${GRIDCORE_DIM_NOTE:-/tmp/gridcore_dim}
light=${GRIDCORE_BACKLIGHT:-/sys/class/pwm/pwmchip0/pwm0/duty_cycle}
if [ -f "$note" ]; then
    read full dark < "$note"
    [ -n "$dark" ] && [ "`cat "$light" 2>/dev/null`" = "$dark" ] && echo "$full" > "$light"
    rm -f "$note"
fi
motor=${GRIDCORE_MOTOR:-/sys/class/gpio/gpio48}
[ -f "$motor/value" ] && echo 1 > "$motor/value"
sync
