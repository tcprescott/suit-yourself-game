"""python3 -m unittest discover -s installer/tests"""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "app"))
from suit_yourself import disc  # noqa: E402
from suit_yourself.run import Problem  # noqa: E402

INFO = """Title: {title}
Game ID: {game}
Disc 1, Revision {revision}

Partition 0
\tTitle: Sample Game Name
\tGame ID: RELSAB (0001000000555045)
\tDisc 1, Revision 0
"""


class Places:
    data = None

    def program(self, name):
        return name


class Disc(unittest.TestCase):
    def check(self, code, text):
        with tempfile.NamedTemporaryFile() as file:
            try:
                disc.check(Places(), lambda command: (code, text.splitlines()), Path(file.name))
            except Problem as problem:
                return str(problem)

    def info(self, game, title="Fortune Street", revision=0):
        return self.check(0, INFO.format(game=game, title=title, revision=revision))

    def test_right_disc(self):
        self.assertIsNone(self.info("ST7E01"))

    def test_wrong_disc(self):
        for game, title, revision, words in (("ST7P01", "BOOM STREET", 0, "European"), ("ST7JGD", "Itadaki", 0, "Japanese"),
                                             ("ST7E02", "Fortune Street", 0, "World Tour"), ("ST7E01", "x", 1, "revision 1"),
                                             ("RMCE01", "Mario Kart Wii", 0, "different game: Mario Kart Wii")):
            with self.subTest(game):
                self.assertIn(words, self.info(game, title, revision))

    def test_unreadable(self):
        self.assertIn("not a copy of a Wii disc", self.check(1, "Failed: disc format error: Unknown disc format"))
        self.assertIn("incomplete", self.check(1, "Failed: Reading partition header 0:1: unexpected end of file"))
        self.assertIn("damaged", self.check(1, "Failed: something else"))

    def test_missing_file(self):
        with self.assertRaises(Problem):
            disc.check(Places(), None, Path("/does/not/exist"))


if __name__ == "__main__":
    unittest.main()
