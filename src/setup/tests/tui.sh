#!/bin/sh
# Walks through the DOS Setup wizard in DOSBox-X on a headless X server and
# captures every page to build/shots/setup-dos-*.png (run in the "test"
# container after python3 tools/build_pack.py --setup):
#
#   docker compose run --rm test sh src/setup/tests/tui.sh
set -u
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
mkdir -p build/shots
cp -r build/setup "$tmp/DISK"
export DISPLAY=:95 SDL_VIDEODRIVER=x11
Xvfb :95 -screen 0 1024x768x24 >/dev/null 2>&1 &
xvfb=$!
trap 'kill $xvfb 2>/dev/null; rm -rf "$tmp"' EXIT
sleep 1
cat > "$tmp/dosbox.conf" <<CONF
[sdl]
output=surface
windowresolution=original
[render]
aspect=false
[cpu]
cycles=max
[autoexec]
mount c $tmp
c:
DISK\\SETUP.EXE
exit
CONF
dosbox-x -conf "$tmp/dosbox.conf" -nolog -nomenu >/dev/null 2>&1 &
sleep 6
shot() { import -window root "$tmp/s.png" && convert "$tmp/s.png" -trim +repage "build/shots/setup-dos-$1.png"; }
key() { xdotool key --delay 80 "$@"; sleep 0.8; }
type_text() { xdotool type --delay 60 "$1"; sleep 0.5; }
shot 1-welcome
key Return; shot 2-directory
key ctrl+u 2>/dev/null; for i in 1 2 3 4 5 6 7 8; do key BackSpace; done
type_text 'C:\RETRO'
key Tab; key Return; sleep 1; shot 3-browse
key Escape
key Tab; key Tab; key Return; sleep 1; shot 4-create
key Return; sleep 1; shot 5-components
key Return; shot 6-options
key Return; sleep 1; shot 7-ready
key Return; sleep 0.2; shot 8-copying
sleep 5; shot 9-done
key space; key Return; sleep 1
