# Setup tests (sourced by tests/run.sh).  A setup distribution is written
# to $tmp with tools/build_pack.py; Retrolities is then installed, updated,
# trimmed, "repaired" from damaged media and removed with silent Setup (/S):
# the DOS Setup (the DOS stub of SETUP.EXE) under DOSBox-X, the Windows
# 3.x, 9x, NT and x64 Setups under Wine.  Every step is checked against the
# files on disk and SETUP.LOG.

st_tree() {  # <dest> : setup distribution, version 1.0
    python3 - "$1" <<'EOF'
import importlib.util, sys
from pathlib import Path
spec = importlib.util.spec_from_file_location("bp", "tools/build_pack.py")
bp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bp)
bp.make_setup_tree(Path("."), Path(sys.argv[1]), version="1.0")
EOF
}

st_bump() {  # <tree> <source> <version> : changes a file, its entry and the version
    python3 - "$@" <<'EOF'
import sys, zlib
from pathlib import Path
tree, source, version = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
f = tree / source.replace("\\", "/")
data = f.read_bytes() + b"\0updated"
f.write_bytes(data)
inf = tree / "SETUP.INF"
out = []
for line in inf.read_text().splitlines():
    p = line.split("|")
    if len(p) >= 6 and p[2] == source:
        p[4], p[5] = str(len(data)), "%08X" % zlib.crc32(data)
        line = "|".join(p)
    if line.startswith("Version="):
        line = "Version=" + version
    out.append(line)
inf.write_text("\r\n".join(out) + "\r\n")
EOF
}

st_has() {  # <label> <file> <text>
    if grep -qF -- "$3" "$2" 2>/dev/null; then ok "$1"; else bad "$1"; fi
}

st_lacks() {  # <label> <file> <text>
    if [ -f "$2" ] && grep -qF -- "$3" "$2"; then bad "$1"; else ok "$1"; fi
}

st_file() {  # <label> <path> [absent]
    if [ "${3:-}" = absent ]; then
        if [ -e "$2" ]; then bad "$1"; else ok "$1"; fi
    elif [ -f "$2" ]; then ok "$1"; else bad "$1"; fi
}

# ---- DOS -------------------------------------------------------------------
if [ -f build/win16/bin/SETUP.EXE ] && [ -f build/dos/bin/SETUP.EXE ] && command -v dosbox-x >/dev/null; then
    st=$tmp/setup-dos
    rm -rf "$st" && mkdir -p "$st"
    st_tree "$st/DISK" >/dev/null
    printf '@echo off\r\nDISK\\SETUP.EXE %%1 %%2 %%3 %%4 > S.TXT\r\nif errorlevel 1 echo FAIL > RC.TXT\r\n' > "$st/T.BAT"
    st_dos() { rm -f "$st/S.TXT" "$st/RC.TXT"; dos_run "$st" "T.BAT $*"; tr -d '\r' < "$st/S.TXT" > "$st/s.out" 2>/dev/null; }
    printf 'SET PATH=Z:\\\r\n' > "$st/AUTOEXEC.BAT"

    st_dos /S /D=C:\\RETRO /PATH
    st_lacks "setup dos: install exit code" "$st/RC.TXT" FAIL
    st_has  "setup dos: install plan" "$st/s.out" "7 new, 0 updated"
    for f in SETUP.EXE README.TXT ARROWD.EXE HELLO.EXE IMGCONV.EXE MAGICDSK.EXE POLARIS.EXE SETUP.LOG; do
        st_file "setup dos: installed $f" "$st/RETRO/$f"
    done
    cmp -s "$st/DISK/DOS/POLARIS.EXE" "$st/RETRO/POLARIS.EXE" && ok "setup dos: copy is identical" \
        || bad "setup dos: copy is identical"
    st_has  "setup dos: log components" "$st/RETRO/SETUP.LOG" "Components=core,arrow,imgconv,magicdsk,polaris,examples"
    st_has  "setup dos: PATH added to AUTOEXEC.BAT" "$st/AUTOEXEC.BAT" 'SET PATH=%PATH%;C:\RETRO'
    st_file "setup dos: AUTOEXEC.BAT backup" "$st/AUTOEXEC.RTX"

    st_bump "$st/DISK" 'DOS\HELLO.EXE' 1.1
    st_dos /S
    st_has  "setup dos: update finds the installation" "$st/s.out" "-> C:\\RETRO"
    st_has  "setup dos: update copies only the changed file" "$st/s.out" "0 new, 1 updated, 6 unchanged, 0 removed"
    cmp -s "$st/DISK/DOS/HELLO.EXE" "$st/RETRO/HELLO.EXE" && ok "setup dos: updated file" || bad "setup dos: updated file"
    st_has  "setup dos: log version" "$st/RETRO/SETUP.LOG" "Version=1.1"
    [ "$(grep -c 'C:\\RETRO' "$st/AUTOEXEC.BAT")" = 1 ] && ok "setup dos: PATH added once" || bad "setup dos: PATH added once"

    st_dos /S /C=arrow
    st_has  "setup dos: deselected components removed" "$st/s.out" "4 removed"
    st_file "setup dos: removed POLARIS.EXE" "$st/RETRO/POLARIS.EXE" absent
    st_file "setup dos: kept ARROWD.EXE" "$st/RETRO/ARROWD.EXE"
    st_has  "setup dos: log after removal" "$st/RETRO/SETUP.LOG" "Components=core,arrow"

    cp "$st/DISK/DOS/ARROWD.EXE" "$st/arrowd.bak"
    printf 'damaged' | dd of="$st/DISK/DOS/ARROWD.EXE" bs=1 seek=100 conv=notrunc 2>/dev/null
    st_dos /S /REPAIR
    st_has  "setup dos: damaged media fails" "$st/RC.TXT" FAIL
    cmp -s "$st/arrowd.bak" "$st/RETRO/ARROWD.EXE" && ok "setup dos: damaged copy not installed" \
        || bad "setup dos: damaged copy not installed"
    st_file "setup dos: no temporary file left" "$st/RETRO/ARROWD.\$\$\$" absent
    cp "$st/arrowd.bak" "$st/DISK/DOS/ARROWD.EXE"

    rm -f "$st/S.TXT" "$st/RC.TXT"
    dos_run "$st" 'RETRO\SETUP.EXE /U /S'
    st_file "setup dos: uninstall removes the directory" "$st/RETRO" absent
    st_lacks "setup dos: uninstall removes the PATH line" "$st/AUTOEXEC.BAT" 'C:\RETRO'
    st_has  "setup dos: uninstall keeps AUTOEXEC.BAT" "$st/AUTOEXEC.BAT" 'SET PATH=Z:\'
fi

# ---- Windows ---------------------------------------------------------------
st_win() {  # <label> <wine prefix> <exe> <install dir name>
    stl=$1 stp=$2 stx=$3 std=$4
    stt=$tmp/setup-$stl
    rm -rf "$stt" && mkdir -p "$stt"
    st_tree "$stt/disk" >/dev/null
    stdir=$stp/drive_c/$std
    st_wine() { (cd "$stt" && DISPLAY=:96 WINEPREFIX=$stp timeout 300 wine "$@" > "$stt/s.out" 2>/dev/null; echo $? > "$stt/rc"); tr -d '\r' < "$stt/s.out" > "$stt/s.txt"; }

    st_wine "disk/$stx" /S /H "/D=C:\\$std"
    [ "$(cat "$stt/rc")" = 0 ] && ok "setup $stl: install exit code" || bad "setup $stl: install exit code"
    st_file "setup $stl: SETUP.LOG" "$stdir/SETUP.LOG"
    st_file "setup $stl: README.TXT" "$stdir/README.TXT"
    # the uninstaller is the Setup for the detected host (SETUP64 on 64-bit Wine)
    stun=$(grep -o '^SETUP[A-Z0-9]*\.EXE' "$stdir/SETUP.LOG" | head -n 1)
    st_file "setup $stl: Setup copied as uninstaller ($stun)" "$stdir/${stun:-none}"
    st_has  "setup $stl: Picasso installed" "$stdir/SETUP.LOG" "PICASSO"
    stlinks=$(find "$stp/drive_c/users" -path '*Programs/Retrolities/*.lnk' 2>/dev/null | wc -l)
    [ "$stlinks" -ge 2 ] && ok "setup $stl: Start menu shortcuts ($stlinks)" || bad "setup $stl: Start menu shortcuts ($stlinks)"

    sthost=$(sed -n 's/^Host=//p' "$stdir/SETUP.LOG" | tr -d '\r')
    stsrc=$(awk -F'|' -v h="$sthost" 'index($2, h) && $4 == "HELLO.EXE" { print $3; exit }' \
        "$stt/disk/SETUP.INF")
    st_bump "$stt/disk" "$stsrc" 1.1
    st_wine "disk/$stx" /S /H
    st_has  "setup $stl: update finds the installation" "$stt/s.txt" "C:\\$std"
    st_has  "setup $stl: update copies only the changed file" "$stt/s.txt" "0 new, 1 updated"
    st_has  "setup $stl: log version" "$stdir/SETUP.LOG" "Version=1.1"

    # runs a copy from the temporary directory, which waits for this one to end
    st_wine "C:\\$std\\$stun" /U /S
    WINEPREFIX=$stp wineserver -w
    [ "$(cat "$stt/rc")" = 0 ] && ok "setup $stl: uninstall exit code" || bad "setup $stl: uninstall exit code"
    st_file "setup $stl: uninstall removes the directory" "$stdir" absent
    stlinks=$(find "$stp/drive_c/users" -path '*Programs/Retrolities*' 2>/dev/null | wc -l)
    [ "$stlinks" = 0 ] && ok "setup $stl: uninstall removes the shortcuts" || bad "setup $stl: uninstall removes the shortcuts ($stlinks)"
}

if command -v wine >/dev/null && command -v Xvfb >/dev/null; then
    Xvfb :96 -screen 0 800x600x24 >/dev/null 2>&1 &
    st_x=$!
    sleep 1
    for st_case in "win9x:SETUP32.EXE" "winnt:SETUPNT.EXE" "win64:SETUP64.EXE"; do
        st_plat=${st_case%%:*}
        st_exe=${st_case#*:}
        st_bin=build/$st_plat/bin/SETUP.EXE
        [ "$st_plat" != win64 ] || st_bin=build/win64/bin/SETUP64.EXE
        [ -f "$st_bin" ] || continue
        st_win "$st_plat" "$tmp/wine-setup-$st_plat" "$st_exe" "RT$(echo "$st_plat" | tr a-z A-Z | cut -c4-)"
        WINEPREFIX="$tmp/wine-setup-$st_plat" wineserver -k >/dev/null 2>&1
    done
    kill $st_x 2>/dev/null
    wait $st_x 2>/dev/null
fi

# ---- the Windows wizard, driven with the keyboard ----------------------------
if command -v Xvfb >/dev/null && command -v xdotool >/dev/null && [ -f build/winnt/bin/SETUP.EXE ]; then
    stg=$tmp/setup-gui
    rm -rf "$stg" && st_tree "$stg" >/dev/null
    rm -f build/shots/setup.log
    GUI_DESKTOP=none GUI_SCREEN=1024x768x24 GUI_WAIT=10 timeout 400 \
        tests/gui.sh "$stg/SETUPNT.EXE" src/setup/tests/tour.sh /H >/dev/null 2>&1
    if [ -s build/shots/setup.log ]; then
        while read -r st_state st_what; do
            if [ "$st_state" = ok ]; then ok "setup gui: $st_what"; else bad "setup gui: $st_what"; fi
        done < build/shots/setup.log
    else
        bad "setup gui: no results"
    fi
fi
