import json
import os
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "app"))
from suit_yourself import __main__ as program, game, links  # noqa: E402
from suit_yourself.places import Places  # noqa: E402

LINK = "suit-yourself://join/ABC234"


class Links(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        kit = Path(folder.name) / "kit"
        kit.mkdir()
        (kit / "kit.json").write_text(json.dumps({"id": "test"}))
        self.places = Places(kit, Path(folder.name) / "Zoë")
        self.box = self.places.user / "invitation.txt"
        for name, value in (("TAKES", 0.5), ("STARTING", 5)):
            change = mock.patch.object(links, name, value)
            change.start()
            self.addCleanup(change.stop)

    def test_nothing_runs(self):
        self.assertFalse(links.deliver(self.places, LINK))
        self.assertEqual(self.box.read_text("utf-8"), LINK)

    def test_running_game_takes_it(self):
        def play():
            while not self.box.exists():
                time.sleep(0.01)
            self.box.unlink()
        player = threading.Thread(target=play)
        player.start()
        self.assertTrue(links.deliver(self.places, LINK))
        player.join()

    def test_clicked_twice(self):
        links.deliver(self.places, LINK)
        self.assertTrue(links.deliver(self.places, "suit-yourself://join/XYZ789"))    # the first is starting the game
        self.assertIn("XYZ789", self.box.read_text("utf-8"))

    def test_left_over(self):
        links.leave(self.places, LINK)
        os.utime(self.box, (1, 1))
        self.assertFalse(links.deliver(self.places, LINK))

    def test_during_setup(self):
        with links.SetupOpen(self.places):
            while not (self.places.data / "setup.open").exists():
                time.sleep(0.01)
            self.assertTrue(links.deliver(self.places, LINK))
            os.utime(self.box, (1, 1))
        self.assertLess(time.time() - self.box.stat().st_mtime, 60)
        self.assertFalse((self.places.data / "setup.open").exists())

    def test_strange_links(self):
        for link in ("suit-yourself://join/" + "A" * 500, "suit-yourself://join/../../x", "file:///etc/passwd", "suit-yourself://join/A\nB",
                     LINK + "\n", "suit-yourself://join/ABC234?server=evil.example", '" --disc x'):
            self.box.unlink(missing_ok=True)
            links.deliver(self.places, link)
            self.assertEqual(self.box.read_text("utf-8"), links.DAMAGED, link)
        for link in ("suit-yourself://", "suit-yourself://join/ABC234/", "suit-yourself://make/abcdefghij0123456789", "SUIT-YOURSELF://JOIN/abc-234"):
            self.box.unlink(missing_ok=True)
            links.deliver(self.places, link)
            self.assertEqual(self.box.read_text("utf-8"), link)

    def start(self, *arguments):
        """What the program does with them: the extra arguments of the game that it starts, or None."""
        with mock.patch.object(sys, "argv", ["Suit Yourself", *arguments]), mock.patch("suit_yourself.places.Places", lambda *_: self.places), \
                mock.patch.object(Places, "is_ready", lambda _: True), mock.patch.object(game, "start") as start:
            program.main()
        return start.call_args.args[1] if start.called else None

    def test_nothing_after_a_link_counts(self):
        self.assertEqual(self.start("--link", LINK, "--disc", "/x", "--", "--evil"), [])
        self.assertTrue(self.box.exists())

    def test_linux_menu(self):    # which starts it without a link
        self.assertEqual(self.start("--link"), [])
        self.assertFalse(self.box.exists())


if __name__ == "__main__":
    unittest.main()
