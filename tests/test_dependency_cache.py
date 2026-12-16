"""Exercise the real legacy dependency resolver with small local ZIPs."""
import hashlib
import json
import os
import sys
from pathlib import Path
import subprocess
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = "2025-07-11"


class DependencyCache(unittest.TestCase):
    def fixture(self, root):
        deps = root / ".deps"
        deps.mkdir()
        archive = deps / f"prebuilt-{VERSION}.zip"
        with zipfile.ZipFile(archive, "w") as out:
            out.writestr("share/obs-deps/VERSION", VERSION + "\n")
            out.writestr("include/probe.h", "fixture\n")
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        manifest = {"dependencies": {"prebuilt": {
            "version": VERSION, "hashes": {"windows-x64": digest},
            "baseUrl": "https://example.invalid", "label": "Fixture dependency"}}}
        (root / "buildspec.json").write_text(json.dumps(manifest), encoding="utf-8")
        script = root / "probe.cmake"
        script.write_text(f'''cmake_minimum_required(VERSION 3.28)
set(CMAKE_CURRENT_SOURCE_DIR "{root.as_posix()}")
include("{(ROOT / "cmake/common/buildspec_common.cmake").as_posix()}")
function(_setup_obs_studio)
  message(STATUS "FIXTURE bootstrap complete")
endfunction()
set(dependencies_dir "{deps.as_posix()}")
set(dependencies_list prebuilt)
set(arch x64)
set(platform windows-x64)
set(prebuilt_filename "prebuilt-VERSION.zip")
set(prebuilt_destination "prebuilt-VERSION")
_check_dependencies()
''', encoding="utf-8")
        return script, archive, deps / f"prebuilt-{VERSION}", deps / ".dependency_prebuilt_x64.sha256", digest

    def run_probe(self, script, *options):
        return subprocess.run(["cmake", *options, "-P", str(script)], text=True,
                              capture_output=True, timeout=15)

    def test_first_extract_and_reuse(self):
        with tempfile.TemporaryDirectory() as tmp:
            script, archive, dest, marker, digest = self.fixture(Path(tmp))
            result = self.run_probe(script)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(marker.read_text(), digest)
            self.assertEqual((dest / "include/probe.h").read_text(), "fixture\n")
            (dest / "local-note").write_text("preserve")
            result = self.run_probe(script)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual((dest / "local-note").read_text(), "preserve")

    def test_corrupt_cached_archive_refused_even_when_marker_exists(self):
        with tempfile.TemporaryDirectory() as tmp:
            script, archive, dest, marker, digest = self.fixture(Path(tmp))
            self.assertEqual(self.run_probe(script).returncode, 0)
            # ZIP can remain structurally valid after a byte-level alteration.
            with zipfile.ZipFile(archive, "a") as out:
                out.writestr("injected.txt", "not pinned")
            corrupted = archive.read_bytes()
            result = self.run_probe(script, f"-DCMAKE_PREFIX_PATH={dest.as_posix()}")
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn("SHA-256 mismatch", result.stderr)
            self.assertEqual(archive.read_bytes(), corrupted)
            self.assertEqual(marker.read_text(), digest)
            self.assertFalse((dest / "injected.txt").exists())

    def test_unowned_destination_not_removed(self):
        with tempfile.TemporaryDirectory() as tmp:
            script, archive, dest, marker, digest = self.fixture(Path(tmp))
            dest.mkdir()
            note = dest / "local-work"
            note.write_text("do not delete")
            result = self.run_probe(script)
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertEqual(note.read_text(), "do not delete")
            self.assertFalse(marker.exists())

    def test_wrong_extracted_version_refused_before_publication(self):
        with tempfile.TemporaryDirectory() as tmp:
            script, archive, dest, marker, digest = self.fixture(Path(tmp))
            with zipfile.ZipFile(archive, "w") as out:
                out.writestr("share/obs-deps/VERSION", "2099-01-01")
            manifest = script.parent / "buildspec.json"
            spec = json.loads(manifest.read_text())
            spec["dependencies"]["prebuilt"]["hashes"]["windows-x64"] = hashlib.sha256(archive.read_bytes()).hexdigest()
            manifest.write_text(json.dumps(spec))
            result = self.run_probe(script)
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn("Dependency version differs from pin", result.stderr)
            self.assertFalse(dest.exists())
            self.assertFalse(marker.exists())

    def test_new_download_verified_before_publication(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            src = root / "source.zip"
            src.write_bytes(b"download fixture")
            dest = root / "cached.zip"
            digest = hashlib.sha256(src.read_bytes()).hexdigest()
            script = root / "download.cmake"
            script.write_text(f"""cmake_minimum_required(VERSION 3.28)
include("{(ROOT / "cmake/common/buildspec_common.cmake").as_posix()}")
starter_verified_archive("{dest.as_posix()}" "{src.as_uri()}" "${{HASH}}")
""")
            result = self.run_probe(script, "-DHASH=" + "0" * 64)
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertFalse(dest.exists())
            self.assertFalse(list(root.glob("cached.zip.download-*")))
            result = self.run_probe(script, "-DHASH=" + digest)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(dest.read_bytes(), src.read_bytes())

    @unittest.skipUnless(os.name == "posix", "POSIX executable argv recorder; native builds are separate")
    def test_legacy_child_cmake_arguments_are_not_shell_quoted(self):
        with tempfile.TemporaryDirectory(prefix="dependency argv ") as tmp:
            root = Path(tmp)
            deps = root / ".deps"
            (deps / "obs-studio-probe").mkdir(parents=True)
            log = root / "args.jsonl"
            recorder = root / "recorder"
            recorder.write_text(
                f"#!{sys.executable}\nimport json,sys\n"
                f"with open({str(log)!r}, 'a') as out: out.write(json.dumps(sys.argv[1:])+'\\n')\n")
            recorder.chmod(0o755)
            script = root / "probe.cmake"
            script.write_text(f"""cmake_minimum_required(VERSION 3.28)
include("{(ROOT / "cmake/common/buildspec_common.cmake").as_posix()}")
set(CMAKE_COMMAND "{recorder.as_posix()}")
set(dependencies_dir "{deps.as_posix()}")
set(_obs_destination obs-studio-probe)
set(_obs_version 31.1.1)
set(CMAKE_PREFIX_PATH "{root.as_posix()}/one;{root.as_posix()}/two")
set(CMAKE_GENERATOR "Visual Studio 17 2022")
set(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION 10.0.22621)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0)
set(arch x64)
_setup_obs_studio()
""")
            for platform in ("WINDOWS", "MACOS"):
                log.unlink(missing_ok=True)
                result = self.run_probe(script, "-DOS_" + platform + "=ON")
                self.assertEqual(result.returncode, 0, result.stderr)
                calls = [json.loads(line) for line in log.read_text().splitlines()]
                self.assertEqual(len(calls), 5)
                args = calls[0]
                self.assertIn(f"-DCMAKE_PREFIX_PATH={root.as_posix()}/one;{root.as_posix()}/two", args)
                if platform == "WINDOWS":
                    self.assertEqual(args[args.index("-A") + 1], "x64,version=10.0.22621")
                    self.assertIn("-DENABLE_SCRIPTING=OFF", args)
                    self.assertIn("-DCMAKE_SYSTEM_VERSION=10.0", args)
                else:
                    self.assertIn("-DCMAKE_OSX_ARCHITECTURES:STRING=arm64;x86_64", args)

    def test_missing_owned_destination_reextracted_not_external_prefix(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            script, archive, dest, marker, digest = self.fixture(root)
            marker.write_text(digest)
            elsewhere = root / "external"
            version = elsewhere / "share/obs-deps/VERSION"
            version.parent.mkdir(parents=True)
            version.write_text(VERSION)
            result = self.run_probe(script, f"-DCMAKE_PREFIX_PATH={elsewhere.as_posix()}")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue((dest / "include/probe.h").is_file())

if __name__ == "__main__":
    unittest.main()
