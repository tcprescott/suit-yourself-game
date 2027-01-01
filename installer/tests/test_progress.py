import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "app"))
from suit_yourself import progress  # noqa: E402


class Steps(unittest.TestCase):
    def setUp(self):
        self.time = 0
        self.news = []

    def make(self, *names):
        return progress.Progress(self.news.append, names, clock=lambda: self.time)

    def translate(self, steps, took):
        """What the translator prints, with the whole step taking `took` seconds."""
        begun, line = self.time, steps.translator()
        line("[translator] Function map: 12,330 entry point(s), 12,330 named (MAP.txt).")
        for name, part in progress.PHASES.items():
            self.time = begun + took * part
            line(f"[translator] phase '{name}': 1.2s (t=3.4s)")
        self.time = begun + took

    def test_whole_run(self):
        steps = self.make("translate", "again", "build", "finish")
        steps.begin("translate")
        self.assertIsNone(self.news[-1].left)    # nothing was measured yet
        self.translate(steps, 30)
        self.assertEqual(self.news[-1].count, "12,330 functions")
        self.assertAlmostEqual(self.news[-1].left, 1.2, places=1)
        steps.begin("again")
        self.assertAlmostEqual(self.news[-1].left, 30)    # like the first time
        self.translate(steps, 30)
        steps.begin("build")
        for done in range(1, 11):
            self.time += 6
            steps.steady(done / 10, whole=True)
            self.assertAlmostEqual(self.news[-1].left, 60 - 6 * done)
        steps.begin("finish")
        steps.at(1)
        self.assertEqual(self.news[-1].part, 1)
        parts = [now.part for now in self.news]
        self.assertEqual(parts, sorted(parts))
        self.assertTrue(all(now.part <= now.until <= 1 for now in self.news))
        self.assertEqual({now.steps for now in self.news}, {4})

    def test_bar_between_news(self):
        now = progress.Now(1, 1, "", "", 0.2, 0.4, 10, None, False, "")
        places = [progress.shown(now, waited) for waited in (0, 5, 10, 20, 1000)]
        self.assertEqual(places, sorted(places))
        self.assertEqual(places[0], 0.2)
        self.assertLess(places[-1], 0.4)    # it never claims more than was reached

    def test_words(self):
        self.assertEqual(progress.words(-3, False), "A few seconds left in this step")
        self.assertEqual(progress.words(38, False), "About 40 seconds left in this step")
        self.assertEqual(progress.words(70, True), "About 1 minute left")
        self.assertEqual(progress.words(130, True), "About 2 minutes left")


if __name__ == "__main__":
    unittest.main()
