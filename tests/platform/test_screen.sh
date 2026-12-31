#!/bin/sh
# gridcore_screen: two programs one after the other show their pictures in one
# window, each one whole and in order; the exit code is the command's; closing
# the window ends the program; without a window nothing is started.
# Usage: test_screen.sh SCREEN_PROGRAM TEST_PROGRAM NEW_FOLDER
s="$1"; t="$2"
rm -rf "$3" && mkdir -p "$3" && cd "$3" || exit 1
fail() { echo "$1"; exit 1; }
export SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software GRIDCORE_NO_WAKE=1 GRIDCORE_FULLSCREEN=1
GRIDCORE_SCREEN_TEST=pictures "$s" sh -c '"$0" show 31 40; sleep 0.2; "$0" show 2016 25; exit 12' "$t" 2> log.txt
[ $? -eq 12 ] || fail "not the command's exit code: $(cat log.txt)"
"$t" check pictures 31 40 2016 25 || exit 1
[ "$(grep -c 'screen:' log.txt)" = 1 ] || fail "not one window: $(cat log.txt)"
# the system closes the window
"$s" "$t" quit 2> log2.txt &
p=$!
sleep 0.6; kill -TERM $p; wait $p
[ $? -eq 0 ] || fail "the program did not end with the window"
# the window's program is killed: ours ends too (it saves), it does not hang
"$s" sh -c '"$0" quit; echo $? > ended' "$t" 2> log3.txt &
p=$!
sleep 0.6; kill -KILL $p; wait $p 2> /dev/null
i=0; while [ ! -s ended ] && [ $i -lt 30 ]; do sleep 0.1; i=$((i + 1)); done
[ "$(cat ended 2> /dev/null)" = 0 ] || fail "a program without its window goes on"
SDL_VIDEODRIVER=none "$s" sh -c 'echo x > started' 2> /dev/null
[ $? -eq 125 ] && [ ! -e started ] || fail "no window: not 125, or the command was started"
echo "screen: passed"
