"""Soma is a dedicated dock plugin, not a media-feature generator."""
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]

class SomaLayout(unittest.TestCase):
    def test_only_declared_dock_resources_and_license_notices(self):
        self.assertEqual({p.relative_to(ROOT / "data").as_posix()
                          for p in (ROOT / "data").rglob("*") if p.is_file()},
                         {"locale/en-US.ini", "licenses/FrameBridge-MIT.txt",
                          "licenses/stb.txt", "third-party/OBS-Helper-LICENSE.txt"})
        locale = (ROOT / "data/locale/en-US.ini").read_text()
        self.assertTrue(all(line.startswith(("Plugin.", "NativeDock."))
                            for line in locale.splitlines() if line.strip()))

    def test_only_native_dock_feature(self):
        schema = json.loads((ROOT / "buildspec.schema.json").read_text())
        self.assertEqual(schema["properties"]["starter"]["properties"]["features"]["items"]["enum"], ["native-dock"])
        self.assertFalse((ROOT / "scripts/init-plugin.py").exists())
        self.assertEqual({p.name for p in (ROOT / "src/features").glob("*.cpp")}, {"native-dock.cpp"})
        self.assertFalse((ROOT / "src/rust").exists())
        self.assertNotIn("StarterDockWidget", (ROOT / "src/features/native-dock-widget.hpp").read_text())

if __name__ == "__main__":
    unittest.main()
