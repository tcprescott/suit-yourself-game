import json
import sys
import tempfile
import tomllib
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "app"))
from suit_yourself import agreement  # noqa: E402
from suit_yourself.places import Places  # noqa: E402


class Agreement(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        kit = Path(folder.name) / "kit"
        kit.mkdir()
        (kit / "kit.json").write_text(json.dumps({"id": "test"}))
        self.places = Places(kit, Path(folder.name) / "Zoë")
        self.config = self.places.user / "Config.toml"

    def read(self):
        return tomllib.loads(self.config.read_text("utf-8"))

    def test_first_start(self):
        self.assertFalse(agreement.answered(self.places))
        agreement.save(self.places, True)
        self.assertEqual(self.read()["online"], {"agreement": agreement.NUMBER})
        self.assertIn("Zoë", self.read()["paths"]["dvd_root"])    # what the game needs is there as well
        self.assertTrue(agreement.answered(self.places))

    def test_no(self):
        agreement.save(self.places, False)
        self.assertEqual(self.read()["online"], {"agreement": 0})
        self.assertTrue(agreement.answered(self.places))

    def test_settings_stay(self):
        self.config.parent.mkdir(parents=True)
        for before in ('[online]\nname = "Zoë"\n\n[video]\nshow_fps = true\n', '[video]\nshow_fps = true\n[online]'):
            self.config.write_text(before, "utf-8")
            agreement.save(self.places, True)
            now = self.read()
            self.assertEqual(now["online"].pop("agreement"), agreement.NUMBER)
            self.assertEqual(now, tomllib.loads(before))

    def test_broken_settings(self):
        self.config.parent.mkdir(parents=True)
        self.config.write_text("[online\n", "utf-8")
        agreement.save(self.places, True)
        self.assertEqual(self.config.read_text("utf-8"), "[online\n")

    def test_same_number_as_the_game(self):
        source = Path(__file__).resolve().parents[2] / "recomp/runtime/src/hle/fs_privacy.cpp"
        self.assertIn(f"kAgreement = {agreement.NUMBER};", source.read_text("utf-8"))


if __name__ == "__main__":
    unittest.main()
