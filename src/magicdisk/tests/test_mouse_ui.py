#!/usr/bin/env python3
"""Drive the real workspace (ui.c) with the mouse: menus, key bar, buttons,
close boxes, lists, map blocks, the wheel and the sector viewer."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from mouse_fixture import floppy

ui = Path(sys.argv[1]).resolve()


def play(root, image, lines, code=4):
    keys = root / 'keys.txt'
    keys.write_text('\n'.join(lines) + '\n')
    screen = root / 'screen.txt'
    result = subprocess.run([str(ui), '--tui', str(image)], capture_output=True, text=True,
                            cwd=root, env=dict(os.environ, MAGICDISK_KEYS=str(keys),
                                               MAGICDISK_SCREEN=str(screen)))
    shown = screen.read_text() if screen.exists() else ''
    assert result.returncode == code, (result.returncode, result.stderr, shown)
    return shown.splitlines()


with tempfile.TemporaryDirectory(prefix='magicdisk-mouse-ui-') as directory:
    root = Path(directory)
    image = root / 'MOUSE.IMG'
    original = floppy(image)
    ready = ['wait:Allocation view ready.']

    # The key bar is clickable: F3 runs the check.
    screen = play(root, image, ready + ['clickon:F3 Check', 'wait:Check finished.'])
    assert 'CHECK COMPLETE' in '\n'.join(screen)

    # Clicking a menu title opens it; clicking the open title again closes it;
    # hovering another title while open switches menus; clicks outside close.
    play(root, image, ready + ['clickon:Diagnose', 'wait:Filesystem check',
                               'clickon:Diagnose', 'absent:Filesystem check',
                               'click:3,1', 'wait:Open image...', 'move:42,1',
                               'wait:Automatic repair...', 'absent:Open image...',
                               'click:40,20', 'absent:Automatic repair...',
                               'wait:Allocation view ready.'])

    # A click on a menu item runs it; a click on a disabled item does nothing.
    play(root, image, ready + ['clickon:Help', 'clickon:About MagicDisk...',
                               'wait:ABOUT MAGICDISK', 'clickon:OK',
                               'absent:ABOUT MAGICDISK', 'wait:Allocation view ready.'])
    play(root, image, ready + ['clickon:Diagnose', 'clickon:Rebuild backup boot...',
                               'wait:Unavailable now', 'wait:Filesystem check',
                               'absent:REVIEW BACKUP BOOT', 'esc', 'absent:Filesystem check'])

    # Alt+letter opens a menu, and switches menus while one is open.
    play(root, image, ready + ['alt:h', 'wait:Keyboard / guide', 'alt:v', 'wait:Allocation map',
                               'absent:Keyboard / guide', 'key:z', 'enter',
                               'wait:|  7 blocks  |  7 clusters'])

    # The wheel moves through the map; a click selects a block and a double
    # click opens its details, whose button opens the sector viewer.
    screen = play(root, image, ready + ['wheeldown', 'wait:Block 65 ', 'click:5,8', 'wait:Block 3 '])
    first = int(screen[20].split()[2].split('-')[0])
    screen = play(root, image, ready + ['dclick:5,8', 'wait:BLOCK DETAILS',
                                        'clickon:Open sector', 'wait:READ-ONLY SECTOR VIEWER'])
    assert f'Disk LBA {first} / 2879' in '\n'.join(screen), (first, screen[3])

    # The [x] close box behaves like Esc, and Cancel declines a review.
    play(root, image, ready + ['enter', 'wait:BLOCK DETAILS', 'clickon:[',
                               'absent:BLOCK DETAILS', 'enter', 'wait:BLOCK DETAILS',
                               'clickon:Close', 'absent:BLOCK DETAILS', 'wait:Allocation view ready.'])

    # A quick double click on a control acts once: the second press cannot
    # reach the window that the first one opened.
    # View > Sector viewer sits over a hex byte of the viewer it opens, where
    # an unfiltered second press would start the byte editor.
    play(root, image, ready + ['clickon:View', 'dclickon:Sector viewer...',
                               'wait:READ-ONLY SECTOR VIEWER', 'absent:SECTOR EDITOR'])

    # Sector viewer: wheel scrolls half pages into the next sector, clickable
    # hints run commands, a double click on a byte starts editing it there,
    # and a click places the cursor on the text side.
    screen = play(root, image, ready + ['f8', 'wait:Disk LBA 33 /', 'wheeldown', 'wait:Page 2/2',
                                        'wheeldown', 'wait:Disk LBA 34 /', 'wheelup',
                                        'wait:Disk LBA 33 /', 'clickon:G: LBA',
                                        'wait:GO TO ABSOLUTE DISK LBA', 'type:36',
                                        'clickon:OK', 'wait:Disk LBA 36 /',
                                        'dclick:14,6', 'wait:SECTOR EDITOR', 'wait:Offset 012',
                                        'click:61,7', 'wait:EDIT TEXT', 'wait:Offset 023',
                                        'type:Z', 'wait:1 changed', 'clickon:F3: revert',
                                        'wait:Edits reverted'])

    # Text entry: preset values start selected; typing replaces them; a
    # click moves the cursor; Home/Del edit in place.
    oem = ready + ['alt:d', 'up', 'up', 'wait:OEM code page...', 'enter', 'wait:OEM CODE PAGE']
    screen = play(root, image, oem + ['type:850', 'home', 'del', 'type:9'])
    assert screen[11][8:12] == '950 ', screen[11]
    screen = play(root, image, oem + ['type:850', 'click:9,11', 'del'])
    assert screen[11][8:11] == '80 ', screen[11]
    play(root, image, oem + ['clickon:Cancel', 'absent:OEM CODE PAGE', 'wait:Allocation view'])
    # Long input scrolls inside the field and never covers the frame.
    screen = play(root, image, oem + ['type:' + 'A' * 70 + 'Z'])
    assert screen[11][74] == '#' and screen[11][70] == 'Z' and screen[11][7] == '#', screen[11]

    # Lists: a click selects and a double click opens; Cancel closes.
    play(root, image, ready + ['f2', 'wait:SELECT VOLUME', 'click:10,8', 'dclick:10,8',
                               'absent:SELECT VOLUME', 'wait:Volume 1/1'])
    play(root, image, ready + ['f3', 'wait:Check finished.', 'f6', 'wait:INSPECTION FINDINGS',
                               'clickon:Esc: close', 'absent:INSPECTION FINDINGS'])

    # The key bar's Esc Exit leaves the program.
    play(root, image, ready + ['clickon:Esc Exit'], code=0)
    assert image.read_bytes() == original, 'mouse navigation must not write the image'
print('PASS: mouse menus, key bar, buttons, close boxes, lists, map, wheel, viewer and text entry')
