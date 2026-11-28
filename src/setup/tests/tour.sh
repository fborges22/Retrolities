# Walks through the Windows Setup wizard (sourced by tests/gui.sh): every
# page is captured to build/shots/setup-*.png, the installation is checked
# and "ok"/"FAIL" lines are written to build/shots/setup.log.
log=build/shots/setup.log
: > "$log"
check() { if eval "$2"; then echo "ok $1" >> "$log"; else echo "FAIL $1" >> "$log"; fi; }
dest="$WINEPREFIX/drive_c/RETROTST"

shot setup-1-welcome
key Return; sleep 1; shot setup-2-directory
key ctrl+a; xdotool type --delay 30 'C:\RETROTST'; sleep 0.5
key Return; sleep 1
key Return; sleep 1                     # "create the directory?" -> Yes
shot setup-3-components
key Return; sleep 1; shot setup-4-options
key Return; sleep 2; shot setup-5-ready
key Return; sleep 0.3; shot setup-6-copying
sleep 6; shot setup-7-done
check "wizard installs the files" "[ -f '$dest/SETUP.LOG' ] && [ -f '$dest/README.TXT' ]"
check "wizard records the components" "grep -q '^Components=core,arrow,picasso,shelliv,imgconv' '$dest/SETUP.LOG'"
key space; sleep 0.3                     # do not open the README
key Return; sleep 2
check "Setup ends after Finish" "! xdotool search --name 'Retrolities Setup' >/dev/null 2>&1"

# second run: the installation is found; remove it through the wizard
wine "$exe" "$@" &
sleep 8
shot setup-8-maintenance
key alt+r; sleep 0.5                     # "Remove it from this computer"
key Return; sleep 1; shot setup-9-confirm
key Return; sleep 4; shot setup-10-removed
check "wizard removes the installation" "[ ! -e '$dest' ]"
key Return; sleep 2
