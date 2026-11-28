"""Host-side tests: python3 -m unittest discover -s tests -p test_build_pack.py."""
import contextlib
import importlib.util
import io
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zipfile
import zlib


spec = importlib.util.spec_from_file_location(
    "build_pack", Path(__file__).resolve().parents[1] / "tools" / "build_pack.py"
)
build_pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build_pack)


class BuildPackTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.output = self.root / "build" / "retrolities.zip"
        self.artifacts = {
            "build/dos/bin/HELLO.EXE": b"DOS binary",
            "build/os2/bin/ARROWO.EXE": b"OS/2 Arrow",
            "build/win16/bin/HELLO.EXE": b"Win16 binary",
            "build/win64/bin/ARROW64.EXE": b"x64 binary",
            "build/win16/lib/l/retro.lib": b"library",
            "build/win9x/obj/hello/hello.obj": b"object",
            "build/winnt/obj/arrow/arrow.map": b"map",
        }
        self.expected = {
            "HELLOD.EXE": b"DOS binary",
            "ARROWO.EXE": b"OS/2 Arrow",
            "HELLO16.EXE": b"Win16 binary",
            "ARROW64.EXE": b"x64 binary",
        }

    def create_artifacts(self, *args, **kwargs):
        for name, data in self.artifacts.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)

    def run_main(self, *args):
        with patch.object(build_pack, "ROOT", self.root), \
                contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            return build_pack.main(list(args))

    def test_builds_all_and_packs_only_executables_at_root(self):
        self.output.parent.mkdir()
        self.output.write_bytes(b"previous ZIP")
        with patch.object(
            build_pack.subprocess, "run", side_effect=self.create_artifacts
        ) as run:
            self.assertEqual(self.run_main("--local"), 0)
        self.assertEqual(run.call_args.args[0], ["make", "all"])
        self.assertEqual(run.call_args.kwargs["cwd"], self.root)
        self.assertTrue(run.call_args.kwargs["check"])
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(set(archive.namelist()), set(self.expected))
            for name, data in self.expected.items():
                self.assertEqual(archive.read(name), data)

    def test_default_uses_docker_and_supports_custom_destination(self):
        output = self.root / "releases" / "all.zip"
        with patch.dict(os.environ, {"UID": "1234", "GID": "5678"}), \
                patch.object(
                    build_pack.subprocess, "run", side_effect=self.create_artifacts
                ) as run:
            self.assertEqual(self.run_main("--output", str(output)), 0)
        self.assertEqual(run.call_args.args[0], [
            "docker", "compose", "run", "--rm", "--build", "-T",
            "build", "make", "all",
        ])
        self.assertEqual(run.call_args.kwargs["env"]["UID"], "1234")
        self.assertEqual(run.call_args.kwargs["env"]["GID"], "5678")
        with zipfile.ZipFile(output) as archive:
            self.assertEqual(set(archive.namelist()), set(self.expected))

    def test_platform_selection_changes_build_targets_and_zip_contents(self):
        with patch.object(
            build_pack.subprocess, "run", side_effect=self.create_artifacts
        ) as run:
            self.assertEqual(
                self.run_main("--local", "--platforms", "win64", "dos", "dos", "-v"), 0
            )
        self.assertEqual(run.call_args.args[0], ["make", "dos", "win64", "V=1"])
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(set(archive.namelist()), {"HELLO.EXE", "ARROW64.EXE"})

    def test_os2_is_a_selectable_packaging_target(self):
        with patch.object(
            build_pack.subprocess, "run", side_effect=self.create_artifacts
        ) as run:
            self.assertEqual(self.run_main("--local", "--platforms", "os2"), 0)
        self.assertEqual(run.call_args.args[0], ["make", "os2"])
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.namelist(), ["ARROWO.EXE"])

    def test_skip_build_and_case_insensitive_executable_filters(self):
        self.create_artifacts()
        with patch.object(build_pack.subprocess, "run") as run:
            self.assertEqual(
                self.run_main("--skip-build", "--executables", "arrow*.exe"), 0
            )
        run.assert_not_called()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(set(archive.namelist()), {"ARROWO.EXE", "ARROW64.EXE"})

    def test_long_names_and_stored_compression(self):
        self.create_artifacts()
        self.assertEqual(
            self.run_main("--skip-build", "--long-names", "--compression", "stored"), 0
        )
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(set(archive.namelist()), {
                "HELLO-dos.EXE", "HELLO-win16.EXE", "ARROWO.EXE", "ARROW64.EXE",
            })
            self.assertTrue(
                all(info.compress_type == zipfile.ZIP_STORED for info in archive.infolist())
            )

    def test_short_names_handle_truncation_and_reserved_case_insensitive_names(self):
        self.artifacts.update({
            "build/dos/bin/hello16.exe": b"reserved",
            "build/win16/bin/ARROW16.EXE": b"Win16 Arrow",
            "build/win9x/bin/ARROW32.EXE": b"Win9x Arrow",
            "build/win16/bin/PICASSO.EXE": b"Win16 paint",
            "build/winnt/bin/PICASSO.EXE": b"NT paint",
            "build/dos/bin/SMALL.com": b"COM binary",
        })
        self.create_artifacts()
        self.assertEqual(self.run_main("--skip-build"), 0)
        with zipfile.ZipFile(self.output) as archive:
            names = archive.namelist()
            self.assertEqual(len(names), len({name.casefold() for name in names}))
            self.assertTrue(all(
                len(Path(name).stem) <= 8 and len(Path(name).suffix) <= 4
                and "/" not in name for name in names
            ))
            self.assertEqual(archive.read("hello16.exe"), b"reserved")
            self.assertEqual(archive.read("HELLO161.EXE"), b"Win16 binary")
            self.assertEqual(archive.read("PICASS16.EXE"), b"Win16 paint")
            self.assertEqual(archive.read("PICASSNT.EXE"), b"NT paint")
            self.assertEqual(archive.read("ARROW16.EXE"), b"Win16 Arrow")
            self.assertEqual(archive.read("ARROW32.EXE"), b"Win9x Arrow")
            self.assertEqual(archive.read("ARROW64.EXE"), b"x64 binary")
            self.assertEqual(archive.read("SMALL.com"), b"COM binary")

    def test_filter_without_matches_preserves_existing_zip(self):
        self.create_artifacts()
        self.output.write_bytes(b"previous ZIP")
        self.assertEqual(
            self.run_main("--skip-build", "--executables", "MISSING.EXE"), 1
        )
        self.assertEqual(self.output.read_bytes(), b"previous ZIP")

    def test_failed_build_preserves_existing_zip(self):
        self.create_artifacts()
        self.output.write_bytes(b"previous ZIP")
        with patch.object(
            build_pack.subprocess, "run",
            side_effect=subprocess.CalledProcessError(2, ["make", "all"]),
        ):
            self.assertEqual(self.run_main("--local"), 1)
        self.assertEqual(self.output.read_bytes(), b"previous ZIP")

    def test_empty_build_does_not_create_zip(self):
        with patch.object(build_pack.subprocess, "run"):
            self.assertEqual(self.run_main("--local"), 1)
        self.assertFalse(self.output.exists())

    def test_pack_failure_preserves_zip_and_removes_temporary_file(self):
        self.create_artifacts()
        self.output.write_bytes(b"previous ZIP")
        with patch.object(
            build_pack.zipfile.ZipFile, "write", side_effect=OSError("write failed")
        ):
            with self.assertRaises(OSError):
                build_pack.pack_artifacts(self.root, self.output)
        self.assertEqual(self.output.read_bytes(), b"previous ZIP")
        self.assertEqual(list(self.output.parent.glob(".retrolities-*")), [])


class SetupTreeTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        for name, data in {
            "build/dos/bin/SETUP.EXE": b"dos setup",
            "build/win16/bin/SETUP.EXE": b"win16 setup with stub",
            "build/win9x/bin/SETUP.EXE": b"win9x setup",
            "build/winnt/bin/SETUP.EXE": b"nt setup",
            "build/win64/bin/SETUP64.EXE": b"x64 setup",
            "build/dos/bin/ARROWD.EXE": b"dos arrow",
            "build/win16/bin/PICASSO.EXE": b"win16 paint",
            "build/winnt/bin/PICASSO.EXE": b"nt paint",
            "build/winnt/bin/SHELLIV.EXE": b"nt shell",
            "build/win64/bin/PICASSO64.EXE": b"x64 paint",
            "build/os2/bin/ARROWO.EXE": b"os2 arrow",
        }.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        (self.root / "README.md").write_text("# Title \u2014 caf\u00e9\n", encoding="utf-8")
        self.tree = self.root / "build" / "setup"

    def manifest(self):
        files = {}
        for line in (self.tree / "SETUP.INF").read_text().splitlines():
            parts = line.split("|")
            if len(parts) == 8:
                files.setdefault(parts[3], []).append(parts)
        return files

    def test_layout_manifest_sizes_and_crcs(self):
        build_pack.make_setup_tree(self.root, self.tree, version="2.5")
        inf = (self.tree / "SETUP.INF").read_bytes()
        self.assertIn(b"\r\nVersion=2.5\r\n", inf)
        self.assertEqual((self.tree / "SETUP.EXE").read_bytes(), b"win16 setup with stub")
        self.assertEqual((self.tree / "SETUP32.EXE").read_bytes(), b"win9x setup")
        self.assertEqual((self.tree / "WIN64" / "PICASSO64.EXE").read_bytes(), b"x64 paint")
        self.assertEqual((self.tree / "README.TXT").read_bytes(), b"# Title -- cafe\r\n")
        self.assertFalse((self.tree / "OS2").exists())
        for entries in self.manifest().values():
            for component, hosts, source, target, size, crc, flags, link in entries:
                data = (self.tree / source.replace("\\", "/")).read_bytes()
                self.assertEqual(int(size), len(data))
                self.assertEqual(int(crc, 16), zlib.crc32(data))

    def test_hosts_prefer_native_builds(self):
        build_pack.make_setup_tree(self.root, self.tree, version="1.0")
        files = self.manifest()
        by_source = {e[2]: e for entries in files.values() for e in entries}
        self.assertEqual(by_source["SETUP.EXE"][1], "D3")
        self.assertEqual(by_source["WIN16\\PICASSO.EXE"][1], "3")
        self.assertEqual(by_source["WINNT\\PICASSO.EXE"][1], "N")      # x64 has its own
        self.assertEqual(by_source["WINNT\\SHELLIV.EXE"][1], "NX")     # x64 uses NT's
        self.assertEqual(by_source["WIN64\\PICASSO64.EXE"][6:], ["SD", "Picasso"])
        self.assertEqual(files["DOS\\ARROWD.EXE"][0][:2], ["dostools", "39"])
        self.assertEqual(files["ARROWD.EXE"][0][:2], ["arrow", "D"])

    def test_cli_setup_packs_the_tree(self):
        output = self.root / "dist.zip"
        with patch.object(build_pack, "ROOT", self.root), \
                contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(build_pack.main(
                ["--skip-build", "--setup", "--setup-version", "3.0", "-o", str(output)]), 0)
        with zipfile.ZipFile(output) as archive:
            names = set(archive.namelist())
            self.assertIn("SETUP.INF", names)
            self.assertIn("WINNT/SHELLIV.EXE", names)
            self.assertIn(b"Version=3.0", archive.read("SETUP.INF"))

    def test_flat_zip_leaves_out_setup(self):
        build_pack.pack_artifacts(self.root, self.root / "flat.zip")
        with zipfile.ZipFile(self.root / "flat.zip") as archive:
            self.assertFalse(any(n.upper().startswith("SETUP") for n in archive.namelist()))


if __name__ == "__main__":
    unittest.main()
