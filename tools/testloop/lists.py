#!/usr/bin/env python3
"""lists.py BUILD [--work DIR]: tries a list with details that is longer than what fits. BUILD is a folder that build.sh
printed.

It scrolls the list of keys with the keyboard, the wheel and the bar beside it, and checks that every line can be reached. It also looks for a "More" button in the menus that had one,
and opens the online settings. Pictures are in the run's folder, which it prints; look at them for the look itself."""
import argparse
import os
import time

import updates
from play import MAIN_MENU, Failure
from updates import check, hands, set_up, title

KEYS = ["Up", "Down", "Left", "Right", "OK, roll the die", "Back", "Next shop", "Previous shop", "View board, take off", "Rules, stock info",
        "With friends, play alone", "Code for phones"]
FIT = 7


def lists(o):
    run, game, player, me = set_up(o, "lists", 12)

    def shot(name):
        time.sleep(1)
        game.shot(run + "/%s.png" % name)

    def shown():
        """The first line that shows. The button prompt "Back" is on the screen too, so only whole runs of the list count."""
        words = [w for w, x, y in sorted(me.texts(), key=lambda t: t[2]) if x < 0.5 and w in KEYS]
        for first in range(len(KEYS) - FIT + 1):
            if words[:FIT] == KEYS[first:first + FIT]: return first
        return words

    def has(what, first):
        end = time.time() + 6
        while shown() != first and time.time() < end: time.sleep(0.3)
        check("%s: the list begins with line %s, and it is %s" % (what, first, shown()), shown() == first)

    def to_main_menu():
        """Escape during a slide gets lost, so it is pressed again when nothing comes of it."""
        for _ in range(3):
            me.key("Escape")
            end = time.time() + 10
            while game.scene() != MAIN_MENU and time.time() < end: time.sleep(0.3)
            if game.scene() == MAIN_MENU: break
        else: raise Failure("menu", "the main menu doesn't come back")
        time.sleep(3)

    def no_more(where):
        check("no More button in " + where, not any(words.startswith("More") for words, _, _ in me.texts()))
    try:
        game.start()
        title(game, player)
        player.until(MAIN_MENU, "A", "the main menu", every=250)
        me.open_ours("Everything that Suit Yourself adds")
        me.see("Help and about"); no_more("Suit Yourself"); shot("suit-yourself")
        me.click("Help and about"); me.see("Report a problem"); no_more("Help and about"); shot("help")
        me.back_to("Tournament")
        to_main_menu()

        me.click("Play Online"); me.see("Online settings"); no_more("Play Online"); shot("play-online")
        me.click("Online settings"); me.see("Server"); shot("online-settings")
        me.back_to("Watch a match")
        to_main_menu()

        me.do(*hands.click(*o.wrench)); me.see("Full screen")
        me.click("Controls"); me.see("Choose"); me.click("Choose"); time.sleep(2)
        me.do("leave")
        has("at first", 0); shot("top")
        for _ in range(FIT - 1): me.key("Down")
        has("down to the last button", 0)
        for line in range(1, len(KEYS) - FIT + 1):
            me.key("Down"); has("down once more", line)
        shot("bottom")
        me.key("Down"); me.see("Original keys"); has("down to the button below", len(KEYS) - FIT)
        me.key("Up"); me.key("Return"); me.see("Add a key"); time.sleep(1); me.key("Left"); has("after the buttons beside it", len(KEYS) - FIT)
        for _ in range(len(KEYS)): me.key("Up")
        has("back at the start", 0)
        me.do(*hands.move(0.4, 0.5))
        for _ in range(FIT + 1): me.do("wheel -1", "wait 6")
        has("the wheel", len(KEYS) - FIT)
        # The bar is 58 of 480ths of the height beside the middle, and goes from 126 to 319.
        x = 0.5 + 58.5 / 480 * o.high / o.wide
        me.do(*hands.drag(x, 310 / 480, x, 128 / 480, 6)); has("dragging the bar up", 0)
        me.do(*hands.drag(x, 130 / 480, x, 317 / 480, 6)); has("dragging it down", len(KEYS) - FIT); shot("dragged")
        check("the game still runs", game.alive())
    except Failure as failure:
        game.shot(run + "/failure.png")
        check("%s: %s" % (failure.kind, failure), False)
    finally: game.stop()


if __name__ == "__main__":
    ask = argparse.ArgumentParser(description=__doc__)
    ask.add_argument("build"); ask.add_argument("--work", default=os.path.expanduser("~/testloop"))
    ask.add_argument("--wide", type=float, default=4, help="the shape of the window"); ask.add_argument("--high", type=float, default=3)
    ask.add_argument("--wrench", type=float, nargs=2, default=(0.567, 0.755), help="where the wrench of the main menu is")
    o = ask.parse_args()
    o.run = os.path.join(o.work, "runs", "lists-" + time.strftime("%H%M%S"))
    print(o.run)
    lists(o)
    raise SystemExit(1 if updates.failures else 0)
