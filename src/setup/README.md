# Retrolities Setup

Setup installs, updates and removes Retrolities. It is styled after
classic installers such as Total Commander's: the screen is covered by a
backdrop that fades from blue to black, with the product name in large
white letters and a drop shadow, and each step is a small dialog box on
top of it.

| Program | Runs on | Front end |
|---|---|---|
| `SETUP.EXE` | MS-DOS 3.3+ and Windows 3.x | DOS: 80x25 text mode wizard (keyboard and mouse); Windows 3.x: native 16-bit wizard. Both are in one file: the DOS wizard is the DOS stub of the Windows program |
| `SETUP32.EXE` | Windows 95/98/ME | native Win32 wizard |
| `SETUPNT.EXE` | Windows NT 4.0/2000/XP | native Win32 wizard |
| `SETUP64.EXE` | 64-bit Windows (Vista to 11) | native x64 wizard |

Start `SETUP.EXE` on any system; it hands over to the native build. The
Windows 3.x Setup starts `SETUP32.EXE` on Windows 9x and `SETUPNT.EXE` on
NT. The 32-bit Setups start `SETUP64.EXE` on 64-bit Windows. Under DOS the
text mode wizard runs.

![Windows Setup](docs/win-components.png)
![DOS Setup](docs/dos-5-components.png)

## The wizard

1. **Welcome.** If Retrolities is already installed, you can update it,
   install it in another directory, or remove it.
2. **Destination directory.** Shows the space required and available.
   **Browse** opens the folder dialog on Windows 9x and later. On DOS and
   Windows 3.x, Setup uses its own directory and drive list. Setup offers
   to create a directory that does not exist.
3. **Components.** Only components that have programs for the running
   system are listed. When updating, clear a component to remove it or
   select one to add it.
4. **Options.** Create a Program Manager group (Windows 3.x) or a Start
   menu folder (Windows 9x and later), and desktop shortcuts for Picasso
   and ShellIV. You can also add the directory to the PATH. On DOS,
   Windows 3.x and 9x, Setup appends a `SET PATH` line to `AUTOEXEC.BAT`
   and keeps a backup in `AUTOEXEC.RTX`. On NT-family systems, it changes
   the user environment. When updating, **Replace all files** repairs an
   installation.
5. **Ready.** Lists the files that are new, changed, unchanged, or
   removed.
6. **Copying.** A progress bar tracks the copy. **Cancel** stops after the
   current file.
7. **Done.** Optionally shows `README.TXT`.

Keys: Tab and Shift+Tab move between fields. Space toggles a check box.
The arrow keys move between radio buttons and list items. Enter presses
the default button and Esc cancels. Alt+letter, or the letter alone
outside an edit field, presses the underlined or highlighted item. The DOS
wizard also supports a mouse (INT 33h driver).

## Updates

The installation directory contains `SETUP.LOG`. It records the version,
the installed components and files (with size and CRC-32), the shortcuts,
and the PATH change. Setup finds an earlier installation in these places:

- **Windows 9x and later:** the Add/Remove Programs entry
- **Windows 3.x:** `[Retrolities] InstallDir=` in `WIN.INI`
- **DOS:** the default directory, `C:\RETRO`
- **Any system:** a directory chosen on the directory page

An update compares every file on disk with the new manifest and copies only
the files that differ. It deletes files that a component no longer has, as
well as the files of components that are cleared. Each file is first
copied to `NAME.$$$` and checked against the manifest CRC. Only then does it
replace the old file. Damaged setup media or an interrupted copy therefore
never leaves a broken program behind. Setup offers **Retry**, **Skip** and
**Abort** when a file cannot be read or written.

## Uninstalling

The Setup copied to the installation directory is the uninstaller. It is
started from the **Uninstall Retrolities** shortcut, from Add/Remove
Programs, or by running `SETUP /U`. It deletes the recorded files and
shortcuts, the program group, the PATH change, and the Add/Remove Programs
entry.

Windows cannot delete a running program. On Windows, the uninstaller
copies itself to the temporary directory and runs that copy. The copy
waits for the first Setup to end and is deleted at the next restart.

## Command line

```text
SETUP [/S] [/U] [/D=dir] [/C=comp,...] [/PATH] [/NOLINKS] [/REPAIR]
```

| Option | Meaning |
|---|---|
| `/S` | Silent: install, update or (with `/U`) remove without questions; the exit code is 0 on success. Progress is written to standard output (DOS, or a redirected Windows Setup) |
| `/U` | Remove the installation |
| `/D=dir` | Destination directory; quote it when it contains spaces: `"/D=C:\Program Files\Retrolities"` |
| `/C=list` | Install only these components (and the required ones), e.g. `/C=arrow,picasso` |
| `/PATH` | Add the directory to the PATH |
| `/NOLINKS` | No program group or shortcuts |
| `/REPAIR` | Copy all files, including unchanged ones |

`/H` and `/W=pid` are internal options. One Setup uses them to start
another without a second hand-over, and to wait for the parent process
before uninstalling.

## Setup distribution

Build the programs, then run `python3 tools/build_pack.py --setup` to create
`build/retrolities-setup.zip`. The same tree is also left in `build/setup`
(see the top-level README):

```text
SETUP.EXE  SETUP32.EXE  SETUPNT.EXE  SETUP64.EXE  SETUP.INF  README.TXT
DOS\  WIN16\  WIN386\  WIN9X\  WINNT\  WIN64\
```

`SETUP.INF` is a text manifest:

```ini
[Setup]
Product=Retrolities
Version=2026.11.28
Group=Retrolities
DirDOS=C:\RETRO

[Components]
; id|name|description|flags (R = required)
arrow|Arrow|TCP throughput tester|

[Files]
; component|hosts|source|destination|size|CRC-32|flags|shortcut name
picasso|3|WIN16\PICASSO.EXE|PICASSO.EXE|150432|F0AE8E35|SD|Picasso
```

The hosts are `D` (DOS), `3` (Windows 3.x), `9` (Windows 9x), `N` (NT
32-bit) and `X` (64-bit Windows). The file flags are `S` (program group or
Start menu item) and `D` (desktop shortcut). Each host gets its native
programs. 64-bit Windows uses the NT programs that have no x64 build. The
DOS programs are also offered on Windows 3.x and 9x as **DOS utilities**,
in a `DOS` subdirectory.

## Source

| File | Contents |
|---|---|
| `core.c` | Install engine: manifest and log, planning, copy and verify, uninstall, `AUTOEXEC.BAT` |
| `inf.c`, `fsys.c` | INI-style parsing and string helpers; files, directories, CRC-32 and free space for DOS/Win16 (DOS handles) and Win32 |
| `wizard.c` | The pages, written once in character cells, their flow, the command line and silent mode |
| `tui.c` | DOS front end: off-screen buffer, 16 background colours, 5x7 block letter title, dialogs, mouse |
| `gui.c` | Windows front end: backdrop, pages built from the cell layout, progress bar, message boxes |
| `sysdos.c`, `syswin.c` | System services: Program Manager DDE, shell links, registry, PATH, hand-over, the temporary uninstaller |
| `res/mkicon.py` | Generates `res/setup.ico` |

Build it with the other projects (`make`). The x64 build is `make win64`.
The Win16 program takes the DOS program as its stub, so build `dos` before
`win16`; `make` does this. The tests are in `test.sh`, which
`tests/run.sh` runs. The DOS wizard is installed, updated, trimmed,
"repaired" from damaged media, and removed under DOSBox-X. The same is
done for the Windows 9x, NT and x64 Setups under Wine. `tests/tour.sh`
drives the Windows wizard with the keyboard, and `tests/tui.sh` captures
the DOS wizard:

```sh
docker compose run --rm test sh src/setup/tests/tui.sh
```
