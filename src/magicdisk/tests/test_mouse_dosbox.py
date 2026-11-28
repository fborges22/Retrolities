#!/usr/bin/env python3
"""Run the DOS executable under headless DOSBox-X with MOUSPLAY as the mouse
driver: the real INT 33h path through DOS/32A must open menus, press key-bar
keys and dialog buttons, scroll with the wheel, double-click map blocks and
run viewer hints. Files written by the session prove each click landed."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from mouse_fixture import floppy

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('executable', type=Path)
parser.add_argument('mouseplay', type=Path)
args = parser.parse_args()
if not shutil.which('dosbox-x'):
    print('SKIP: dosbox-x is not installed')
    sys.exit(0)

KEYS = {'M': 0x324d, '.': 0x342e, 'T': 0x1454, 'X': 0x2d58, 'S': 0x1f53, 'B': 0x3042,
        'I': 0x1749, 'N': 0x314e, 'enter': 0x1c0d}


def step(cue, action, absent=''):
    return f'0|{cue}|{absent}|{action}\n'


def typing(cue, text):
    return ''.join(step(cue, f'K:{KEYS[c]:04x}') for c in text)


script = (
    step('Allocation view ready.', 'C:9,24') +            # key bar: F3 Check
    step('Check finished.', 'C:3,1') +                    # open the Disk menu
    step('Open image...', 'C:3,1') +                      # its title closes it
    step('Check finished.', 'C:44,24', 'Open image...') +  # key bar: F7 Save
    typing('SAVE REPORT TO A SEPARATE DISK', 'M.TXT') +
    step('M.TXT', 'C:29,13') +                            # OK button
    step('Report saved.', 'W:1') +                        # wheel: next map row
    step('Block 65 ', 'D:3,8') +                          # double-click block 1
    step('BLOCK DETAILS', 'C:30,15') +                    # Open sector button
    step('READ-ONLY SECTOR VIEWER', 'W:1') +              # page 2 of LBA 33
    step('Page 2/2', 'W:1') +                             # LBA 34
    step('Disk LBA 34 /', 'C:30,22') +                    # hint: X: export
    typing('TO A NEW FILE', 'S.BIN') +
    step('S.BIN', 'C:29,13') +                            # OK button
    step('Exported', 'C:2,2') +                           # viewer close box
    step('F9 Fix', 'C:68,24'))                            # key bar: Esc Exit

with tempfile.TemporaryDirectory(prefix='magicdisk-mouse-dos-') as directory:
    root = Path(directory)
    image = floppy(root / 'SAMPLE.IMG')
    shutil.copy(args.executable, root / 'MAGICDSK.EXE')
    shutil.copy(args.mouseplay, root / 'MOUSPLAY.EXE')
    (root / 'MOUSE.SCR').write_text(script)
    (root / 'RUN.BAT').write_text('@echo off\r\nMOUSPLAY MOUSE.SCR\r\nMAGICDSK --tui SAMPLE.IMG\r\n'
                                  'echo done> DONE.TXT\r\nexit\r\n')
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    result = subprocess.run(['dosbox-x', '-silent', '-nogui', '-nomenu', '-defaultconf',
                             '-set', 'cpu cycles=max', '-c', f'MOUNT C "{root}"', '-c', 'C:',
                             '-c', 'RUN.BAT'], cwd=root, env=env, capture_output=True,
                            text=True, timeout=300)
    names = {p.name.upper(): p for p in root.iterdir()}
    assert 'DONE.TXT' in names, ('MagicDisk did not exit through the key bar', result.stdout[-2000:])
    assert 'M.TXT' in names, 'F3/F7 key-bar clicks or the prompt OK button failed'
    assert 'MagicDisk 0.3' in names['M.TXT'].read_text(errors='replace')
    assert 'S.BIN' in names, 'map double click, details button, wheel or export hint failed'
    assert names['S.BIN'].read_bytes() == image[34 * 512:35 * 512], 'wheel did not reach LBA 34'
    assert names['SAMPLE.IMG'].read_bytes() == image, 'mouse session wrote to the image'
print('PASS: DOS/32A INT 33h mouse: menus, key bar, buttons, wheel, map, viewer hints, close box')
