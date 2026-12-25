"""Exercise actual CPack against synthetic private workspace state only."""
import os
import pathlib
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class SourcePackagePrivacy(unittest.TestCase):
    def test_source_archive_excludes_ignored_workspace_state(self):
        with tempfile.TemporaryDirectory(prefix="obs-source-privacy-") as tmp:
            work = pathlib.Path(tmp)
            src = work / "project"
            import shutil
            # Test the actual Soma source, not a freshly generated demo project.
            paths = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).split(b"\0")
            for raw in paths:
                if not raw:
                    continue
                relative = pathlib.Path(os.fsdecode(raw))
                original = ROOT / relative
                if original.is_file() and not original.is_symlink():
                    dest = src / relative
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(original, dest)
            # Never use real secrets or inspect a live source archive.
            private = [".meristem/local/canary.txt", ".env", ".env.local",
                       ".deps/canary.txt", ".venv/canary.txt",
                       "build/canary.txt", "build_local/canary.txt",
                       "CMakeUserPresets.json", "scripts/__pycache__/canary.pyc",
                       "src/rust/pixels/target/canary.txt"]
            for name in private + [".meristem/PROJECT.md"]:
                p = src / name
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text("SYNTHETIC_SOURCE_PACKAGE_CANARY")
            build = work / "build"
            args = ["cmake", "-S", str(src), "-B", str(build), "-G", "Ninja"]
            sdk = os.environ.get("OBS_TEMPLATE_LIBOBS_DIR")
            if sdk:
                args.append(f"-Dlibobs_DIR={sdk}")
            subprocess.run(args, check=True, capture_output=True)
            subprocess.run(["cpack", "--config", str(build / "CPackSourceConfig.cmake"),
                            "-B", str(work / "packages")],
                           cwd=build, check=True, capture_output=True)
            archives = list((work / "packages").glob("*.tar.xz")) + list((src / "release").glob("*.tar.xz"))
            self.assertEqual(len(archives), 1)
            with tarfile.open(archives[0]) as archive:
                names = {str(pathlib.PurePosixPath(*pathlib.PurePosixPath(n).parts[1:]))
                         for n in archive.getnames()}
            self.assertIn(".meristem/PROJECT.md", names)
            self.assertIn("src/plugin-main.c", names)
            self.assertIn("src/soma/synapse.hpp", names)
            self.assertIn("src/soma/request-cost.hpp", names)
            self.assertIn("src/soma/settings-ledger.hpp", names)
            self.assertIn("src/soma/local-speech-client.hpp", names)
            self.assertIn("docs/SOMA_SETTINGS_LEDGER_V1.md", names)
            self.assertIn("src/features/native-dock.cpp", names)
            self.assertFalse(any(n.startswith("data/effects/") or n.startswith("src/runtime/") for n in names))
            self.assertEqual(set(private) & names, set(), "Private canaries leaked into CPack")


if __name__ == "__main__":
    unittest.main()
