"""What setup is doing, for the window and the command line: which step, why it's needed, how far it is, and how long it still takes.
A time is only given when it was measured on this computer, in this run."""
import re
import time
from dataclasses import dataclass

# Name: share of the bar, title, what happens and why. The shares are about the time that each step took on a computer with 4 cores.
STEPS = {
    "disc": (10, "Copying the game from your disc file",
             "Every file is checked on the way, so a damaged copy is noticed now and not in the middle of a match."),
    "translate": (20, "Translating the game's program",
                  "The program on your disc is made for the Wii. Its thousands of functions are rewritten for this computer."),
    "again": (20, "Translating it once more, with what was missing",
              "The first time through showed functions that the disc's own list leaves out. Now they are included too."),
    "build": (45, "Building the game",
              "The translated program is turned into one that runs fast on this computer. This uses most of its processor."),
    "finish": (5, "Putting the game together", "The built parts and the rest of Suit Yourself become one program."),
}
# How far the translator is when it says that it finished one of these.
PHASES = {"discovery": 0.31, "canonical decode + local contracts": 0.38, "interprocedural guest ABI": 0.41, "ABI prewarm": 0.52,
          "state-free refinement": 0.56, "emission wave + bundle write": 0.96}
FIRST = PHASES["discovery"]


@dataclass
class Now:
    step: int              # from 1
    steps: int
    title: str
    why: str
    part: float            # of the whole bar
    until: float           # where the bar will be at the next news, which are about `seconds` away
    seconds: float
    left: float | None     # seconds, if known
    whole: bool            # `left` is for everything, not only for this step
    count: str             # "12 of 89 parts"


class Progress:
    def __init__(self, tell, names, clock=time.monotonic):
        self.tell, self.names, self.clock = tell, list(names), clock
        self.total = sum(STEPS[name][0] for name in self.names)
        self.took = {}
        self.name = None

    def begin(self, name):
        self.end()
        self.name, self.started, self.count = name, self.clock(), ""
        if pace := self.pace():
            self.at(0, until=FIRST, seconds=pace * FIRST, left=pace)
        else:
            self.at(0)

    def pace(self):
        """How long the translator takes, if that was measured already: the second time through is like the first."""
        return self.took.get("translate") if self.name == "again" else None

    def end(self):
        if self.name:
            self.took[self.name] = self.spent()
            self.name = None

    def spent(self):
        return self.clock() - self.started

    def at(self, part, until=None, seconds=0, left=None, whole=False, count=None):
        """part and until are of this step, from 0 to 1."""
        if count is not None:
            self.count = count
        share, title, why = STEPS[self.name]
        index = self.names.index(self.name)
        before = sum(STEPS[name][0] for name in self.names[:index])
        place = [(before + share * min(max(value, 0), 1)) / self.total for value in (part, max(part, until or 0))]
        self.tell(Now(index + 1, len(self.names), title, why, *place, seconds, left, whole, self.count))

    def steady(self, part, whole=False, count=None, sure=0.1):
        """For work at an even pace: the time left follows from what is done."""
        known = part >= sure and self.spent() > 3
        self.at(part, left=self.spent() / part * (1 - part) if known else None, whole=whole, count=count)

    def translator(self):
        """Returns what reads the translator's lines during this step."""
        # The first time, the first phase shows the pace. Until then the bar moves as on a computer with 4 cores.
        pace = self.pace()
        begun = self.spent()
        self.at(begun / pace if pace else 0.01, until=FIRST, seconds=(pace or 40) * FIRST, left=pace and pace - begun)

        def line(text):
            nonlocal pace
            if found := re.search(r"Function map: ([\d,]+) entry", text):
                part = min(self.spent() / pace, FIRST) if pace else 0.02
                self.at(part, until=FIRST, seconds=(pace or 40) * (FIRST - part), left=pace and pace * (1 - part), count=found[1] + " functions")
            elif (found := re.search(r"phase '(.+?)'", text)) and found[1] in PHASES:
                part = PHASES[found[1]]
                pace = self.spent() / part
                after = next((mark for mark in PHASES.values() if mark > part), 1)
                self.at(part, until=after, seconds=(after - part) * pace, left=(1 - part) * pace)
        return line


def words(seconds, whole):
    """The time left, as roughly as it is known."""
    end = " left" if whole else " left in this step"
    if seconds < 10:
        return "A few seconds" + end
    if seconds < 55:
        return f"About {max(10, round(seconds / 10) * 10)} seconds{end}"
    minutes = max(1, round(seconds / 60))
    return f"About {minutes} minute{'s' if minutes > 1 else ''}{end}"


def clock(seconds):
    return f"{int(seconds) // 60}:{int(seconds) % 60:02}"


def shown(now, waited):
    """Where the bar is `waited` seconds after the news. Between news it moves at the expected pace, and ever slower once that is over."""
    if now.until <= now.part or now.seconds <= 0:
        return now.part
    x = waited / now.seconds
    return now.part + (now.until - now.part) * (0.9 * x if x < 1 else 1 - 0.1 / x)
