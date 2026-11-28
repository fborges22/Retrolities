#!/usr/bin/env python3
"""Build utilities and package them: executables at the root of a ZIP, or
(with --setup) a setup distribution for Retrolities Setup."""
import argparse
from collections import Counter
import datetime
import fnmatch
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unicodedata
import zipfile
import zlib


ROOT = Path(__file__).resolve().parent.parent
PLATFORMS = ("dos", "os2", "win16", "win386", "win9x", "winnt", "win64")
SUFFIXES = {
    "dos": "D", "os2": "2", "win16": "16", "win386": "386",
    "win9x": "9X", "winnt": "NT", "win64": "64",
}
# Setup programs only work in a setup distribution (they need SETUP.INF).
SETUP_PROGRAMS = {"SETUP.EXE", "SETUP64.EXE"}


def archive_entries(files, long_names=False):
    counts = Counter(path.name.casefold() for path in files)
    entries = {}
    used = set()

    # Reserve unique 8.3 names before allocating shortened platform variants.
    for path in files:
        if counts[path.name.casefold()] == 1 and (
            long_names or re.fullmatch(r"[A-Za-z0-9_-]{1,8}\.[A-Za-z0-9]{1,3}", path.name)
        ):
            entries[path] = path.name
            used.add(path.name.casefold())

    for path in files:
        if path in entries:
            continue
        platform = path.parent.parent.name
        stem = re.sub(r"[^A-Z0-9_-]", "_", path.stem.upper())
        extension = path.suffix.upper()
        suffix = SUFFIXES[platform]
        if counts[path.name.casefold()] == 1:
            existing_suffix = "32" if platform == "win9x" else suffix
            if stem.endswith(existing_suffix):
                stem = stem[:-len(existing_suffix)]
                suffix = existing_suffix
        number = 0
        while True:
            if long_names:
                tail = f"-{platform}" + (f"-{number}" if number else "")
                name = f"{path.stem}{tail}{path.suffix}"
            else:
                tail = suffix + (str(number) if number else "")
                if len(tail) >= 8:
                    raise ValueError(f"Cannot allocate a unique 8.3 name for {path}")
                name = f"{stem[:8 - len(tail)]}{tail}{extension}"
            if name.casefold() not in used:
                break
            number += 1
        entries[path] = name
        used.add(name.casefold())
    return [(path, entries[path]) for path in files]


def pack_artifacts(
    root, output, platforms=PLATFORMS, patterns=(), long_names=False,
    compression=zipfile.ZIP_DEFLATED, compression_level=9,
):
    files = []
    for platform in platforms:
        for path in sorted((root / "build" / platform / "bin").glob("*")):
            if (
                path.is_file() and not path.is_symlink()
                and path.suffix.upper() in (".EXE", ".COM")
                and path.name.upper() not in SETUP_PROGRAMS
                and path.resolve() != output
                and (not patterns or any(
                    fnmatch.fnmatchcase(path.name.upper(), pattern.upper())
                    for pattern in patterns
                ))
            ):
                files.append(path)
    if not files:
        raise ValueError("No executables found for the selected platforms and filters")
    entries = archive_entries(files, long_names)

    output.parent.mkdir(parents=True, exist_ok=True)
    # Replace the destination only after the entire archive has been written.
    with tempfile.NamedTemporaryFile(
        dir=output.parent, prefix=".retrolities-", suffix=".zip", delete=False
    ) as temporary:
        temporary_path = Path(temporary.name)
    try:
        with zipfile.ZipFile(
            temporary_path, "w", compression=compression,
            compresslevel=compression_level,
        ) as archive:
            for path, name in entries:
                archive.write(path, name)
        temporary_path.replace(output)
    finally:
        temporary_path.unlink(missing_ok=True)
    return len(files)


# ---- setup distribution ------------------------------------------------------
#
# Layout (all names 8.3):
#   SETUP.EXE     Windows 3.x Setup with the DOS Setup as its DOS stub
#   SETUP32.EXE   Windows 95/98/ME      SETUPNT.EXE  Windows NT/2000/XP
#   SETUP64.EXE   x64 Windows           SETUP.INF    manifest
#   README.TXT    DOS\  WIN16\  WIN386\  WIN9X\  WINNT\  WIN64\   programs
#
# SETUP.INF [Files] lines: component|hosts|source|destination|size|crc|flags|link
# hosts: D DOS, 3 Windows 3.x, 9 Windows 9x, N Windows NT 32-bit, X x64 Windows;
# flags: S program group / Start menu item, D desktop shortcut candidate.

SETUP_PRODUCT = "Retrolities"
SETUP_PUBLISHER = "Felipe Andrade Allemand Borges"
SETUP_COMPONENTS = (
    ("core", "Retrolities", "Setup, uninstaller and documentation", "R"),
    ("arrow", "Arrow", "TCP throughput tester", ""),
    ("picasso", "Picasso", "paint program", ""),
    ("shelliv", "ShellIV", "Program Manager and File Manager replacement", ""),
    ("imgconv", "imgconv", "picture converter", ""),
    ("magicdsk", "MagicDisk", "FAT disk diagnosis and repair", ""),
    ("polaris", "Polaris", "boot manager installer", ""),
    ("dostools", "DOS utilities", "DOS programs in a DOS subdirectory", ""),
    ("examples", "Examples", "Hello world sample programs", ""),
)
SETUP_DIRS = {
    "dos": "DOS", "win16": "WIN16", "win386": "WIN386", "win9x": "WIN9X",
    "winnt": "WINNT", "win64": "WIN64",
}
SETUP_HOSTS = {"dos": "D", "win16": "3", "win386": "3", "win9x": "9", "winnt": "N", "win64": "X"}
SETUP_EXES = (          # (platform, file, name on the disk, hosts)
    ("win16", "SETUP.EXE", "SETUP.EXE", "D3"),
    ("win9x", "SETUP.EXE", "SETUP32.EXE", "9"),
    ("winnt", "SETUP.EXE", "SETUPNT.EXE", "N"),
    ("win64", "SETUP64.EXE", "SETUP64.EXE", "X"),
)


def program_info(name):
    """Component, link name and flags of a built program."""
    stem = Path(name).stem.upper()
    if stem.startswith("ARROW"):
        gui = stem not in ("ARROWD", "ARROWM", "ARROWO")
        return "arrow", ("Arrow" if gui else ""), ("S" if gui else "")
    if stem.startswith("PICASSO"):
        return "picasso", "Picasso", "SD"
    if stem == "SHELLIV":
        return "shelliv", "ShellIV", "SD"
    if stem == "HELLOWIN":
        return "examples", "Hello Windows", "S"
    if stem == "HELLO":
        return "examples", "", ""
    if stem == "MAGICDSK":
        return "magicdsk", "", ""
    return stem.lower()[:11], "", ""


def text_file(markdown):
    """README.md as a DOS text file (ASCII, CRLF)."""
    table = {"\u2014": "--", "\u2013": "-", "\u2018": "'", "\u2019": "'", "\u201c": '"',
             "\u201d": '"', "\u2026": "...", "\u2192": "->", "\u00d7": "x"}
    text = "".join(table.get(ch, ch) for ch in markdown)
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode("ascii")
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")


def default_version(root):
    try:
        out = subprocess.run(
            ["git", "log", "-1", "--format=%cd", "--date=format:%Y.%m.%d"],
            cwd=root, capture_output=True, text=True, check=True,
        ).stdout.strip()
        if re.fullmatch(r"\d{4}\.\d{2}\.\d{2}", out):
            return out
    except (OSError, subprocess.CalledProcessError):
        pass
    return datetime.date.today().strftime("%Y.%m.%d")


def make_setup_tree(root, dest, platforms=PLATFORMS, version=None):
    """Writes a setup distribution into dest (replaced). Returns the file count."""
    version = version or default_version(root)
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    files = []          # (component, hosts, source, destination, data, flags, link)

    def add(component, hosts, source, target, data, flags="", link=""):
        files.append((component, hosts, source, target, data, flags, link))
        path = dest / source.replace("\\", "/")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    for platform, name, disk, hosts in SETUP_EXES:
        path = root / "build" / platform / "bin" / name
        if platform in platforms and path.is_file():
            add("core", hosts, disk, disk, path.read_bytes(), "S", "Uninstall " + SETUP_PRODUCT)
    if not any(f[2] == "SETUP.EXE" for f in files):
        dos_setup = root / "build" / "dos" / "bin" / "SETUP.EXE"
        if "dos" in platforms and dos_setup.is_file():
            add("core", "D", "SETUP.EXE", "SETUP.EXE", dos_setup.read_bytes())
    if not files:
        raise ValueError("Setup is not built for the selected platforms")
    readme = root / "README.md"
    if readme.is_file():
        add("core", "D39NX", "README.TXT", "README.TXT",
            text_file(readme.read_text(encoding="utf-8")), "S", "Read Me")

    programs = {}       # platform -> [(path, component, link, flags)]
    for platform in SETUP_DIRS:
        if platform not in platforms:
            continue
        for path in sorted((root / "build" / platform / "bin").glob("*")):
            if (not path.is_file() or path.suffix.upper() not in (".EXE", ".COM")
                    or path.name.upper() in SETUP_PROGRAMS):
                continue
            programs.setdefault(platform, []).append((path,) + program_info(path.name))
    x64_components = {item[1] for item in programs.get("win64", [])}
    taken = {}          # host -> set of destination names
    for platform, items in programs.items():
        for path, component, link, flags in items:
            hosts = SETUP_HOSTS[platform]
            if platform == "winnt" and component not in x64_components:
                hosts += "X"
            hosts = "".join(h for h in hosts if path.name.upper() not in taken.get(h, set()))
            if not hosts:
                continue
            for h in hosts:
                taken.setdefault(h, set()).add(path.name.upper())
            source = SETUP_DIRS[platform] + "\\" + path.name.upper()
            add(component, hosts, source, path.name.upper(), path.read_bytes(), flags, link)
            if platform == "dos":       # also offered at the Windows 3.x/9x DOS prompt
                files.append(("dostools", "39", source, "DOS\\" + path.name.upper(),
                              path.read_bytes(), "", ""))

    used = {f[0] for f in files}
    lines = [
        "; %s setup manifest, written by tools/build_pack.py" % SETUP_PRODUCT,
        "[Setup]",
        "Product=" + SETUP_PRODUCT,
        "Version=" + version,
        "Publisher=" + SETUP_PUBLISHER,
        "Group=" + SETUP_PRODUCT,
        "Readme=README.TXT",
        "DirDOS=C:\\RETRO",
        "DirWin=C:\\RETRO",
        "",
        "[Components]",
    ]
    known = {c[0] for c in SETUP_COMPONENTS}
    components = list(SETUP_COMPONENTS) + [
        (c, c.capitalize(), "", "") for c in sorted(used - known)]
    lines += ["|".join(c) for c in components if c[0] in used]
    lines += ["", "[Files]"]
    for component, hosts, source, target, data, flags, link in files:
        lines.append("|".join((component, hosts, source.replace("/", "\\"), target,
                               str(len(data)), "%08X" % zlib.crc32(data), flags, link)))
    (dest / "SETUP.INF").write_bytes(("\r\n".join(lines) + "\r\n").encode("ascii"))
    return len({f[2] for f in files}) + 1


def pack_tree(tree, output, compression=zipfile.ZIP_DEFLATED, compression_level=9):
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(
        dir=output.parent, prefix=".retrolities-", suffix=".zip", delete=False
    ) as temporary:
        temporary_path = Path(temporary.name)
    try:
        with zipfile.ZipFile(
            temporary_path, "w", compression=compression, compresslevel=compression_level,
        ) as archive:
            for path in sorted(tree.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(tree).as_posix())
        temporary_path.replace(output)
    finally:
        temporary_path.unlink(missing_ok=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--local", action="store_true",
        help="run make directly (requires the configured build toolchain)",
    )
    parser.add_argument(
        "-o", "--output", type=Path,
        help="ZIP destination (default: build/retrolities.zip, "
             "or build/retrolities-setup.zip with --setup)",
    )
    parser.add_argument(
        "--setup", action="store_true",
        help="package a setup distribution (SETUP.EXE, SETUP.INF and the programs "
             "in per-platform directories); the tree is also left in build/setup",
    )
    parser.add_argument(
        "--setup-version", metavar="VERSION",
        help="version recorded in SETUP.INF (default: date of the last commit)",
    )
    parser.add_argument(
        "-p", "--platforms", nargs="+", choices=PLATFORMS,
        help="platforms to build and package (default: all five)",
    )
    parser.add_argument(
        "-e", "--executables", nargs="+", metavar="GLOB",
        help="package only matching original filenames (case-insensitive; quote globs)",
    )
    parser.add_argument(
        "--skip-build", action="store_true",
        help="package existing executables without invoking the build",
    )
    parser.add_argument(
        "--long-names", action="store_true",
        help="use full platform suffixes for duplicate names (e.g. HELLO-win16.EXE)",
    )
    parser.add_argument(
        "--compression", choices=("deflated", "stored"), default="deflated",
        help="ZIP compression method (default: deflated)",
    )
    parser.add_argument(
        "--compression-level", type=int, choices=range(10), default=9,
        metavar="0-9", help="deflate compression level (default: 9; ignored for stored)",
    )
    parser.add_argument(
        "-v", "--verbose", action="store_true",
        help="show full compiler and linker commands",
    )
    args = parser.parse_args(argv)
    if args.output is None:
        args.output = ROOT / "build" / (
            "retrolities-setup.zip" if args.setup else "retrolities.zip")
    output = args.output.resolve()
    platforms = tuple(p for p in PLATFORMS if not args.platforms or p in args.platforms)
    command = ["make", *(platforms if args.platforms else ("all",))]
    if args.verbose:
        command.append("V=1")
    env = os.environ.copy()
    if not args.local:
        command = [
            "docker", "compose", "run", "--rm", "--build", "-T",
            "build", *command,
        ]
        if hasattr(os, "getuid"):
            env.setdefault("UID", str(os.getuid()))
            env.setdefault("GID", str(os.getgid()))

    try:
        if not args.skip_build:
            subprocess.run(command, cwd=ROOT, env=env, check=True)
        compression = (zipfile.ZIP_DEFLATED if args.compression == "deflated"
                       else zipfile.ZIP_STORED)
        if args.setup:
            tree = ROOT / "build" / "setup"
            count = make_setup_tree(ROOT, tree, platforms, args.setup_version)
            pack_tree(tree, output, compression, args.compression_level)
        else:
            count = pack_artifacts(
                ROOT, output, platforms, args.executables, args.long_names,
                compression, args.compression_level,
            )
    except subprocess.CalledProcessError as error:
        print(f"Build failed (exit {error.returncode}); ZIP not updated.", file=sys.stderr)
        return 1
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        print(f"Build/package failed: {error}", file=sys.stderr)
        return 1
    print(f"Packed {count} {'files' if args.setup else 'executables'} into {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
