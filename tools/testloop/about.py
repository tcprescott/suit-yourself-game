#!/usr/bin/env python3
"""about.py BUILD [--work DIR]: goes through Suit Yourself > Help and about. BUILD is a folder that build.sh printed.

It opens every page of the credits, checks that a line offers its page and that the browser only gets it after a yes, and
that Back leads where it should. Pictures are in the run's folder, which it prints; look at them for the look itself."""
import argparse
import os
import struct
import time

import updates
from play import MAIN_MENU, Failure
from updates import check, set_up, title

LANGUAGE = 0x80817604    # what Language::GetSoftLanguage answers


def about(o):
    run, game, player, me = set_up(o, "about", 9)
    opened = run + "/bin/opened"

    def shot(name):
        time.sleep(1)
        game.shot(run + "/%s.png" % name)
    try:
        game.start()
        title(game, player)
        player.until(MAIN_MENU, "A", "the main menu", every=250)
        me.open_ours("Everything that Suit Yourself adds")
        me.see("Tournament"); shot("menu")
        me.click("Help and about"); me.see("Report a problem"); shot("about")
        me.click("Version 0.1.8"); me.see("Look now"); shot("version")
        me.back_to("Report a problem")
        me.click("Credits"); me.see("Modding community"); shot("credits")
        me.click("Modding community"); me.see("Custom Street World Tour"); shot("community")
        me.click("Fortune Avenue"); me.see("Open its page"); shot("question")
        me.click("No"); time.sleep(1)
        check("no page was opened without a yes", not os.path.exists(opened))
        me.click("Fortune Avenue"); me.see("Open its page"); me.key("Return"); time.sleep(3)
        with open(opened) as f: pages = f.read().split()
        check("a yes opened its page: %s" % pages, pages == ["https://github.com/FortuneStreetModding/fortune-avenue-qt"])
        me.back_to("Modding community")
        me.click("Boards, music and textures"); me.see("nikkums.io"); shot("downloads")
        me.back_to("Modding community")
        me.click("Projects and libraries")
        for number, name in enumerate(("WiiCompiled", "Inter", "AppImage runtime")):
            if number: me.key("Right")
            me.see(name); shot("projects-%d" % (number + 1))
        me.back_to("Modding community")
        me.back_to("Report a problem")
        me.click("Who made this?"); me.see("unofficial fan project"); shot("who")
        me.key("Return"); me.see("Synack"); shot("ai")
        me.key("Return"); time.sleep(2)
        me.click("License"); me.see("GNU GPL"); shot("license")
        me.key("Return"); time.sleep(2)
        me.back_to("Tournament")
        # The longest texts, in the languages that have their own. Only our words change: the disc was read in English.
        for number, code, words in ((3, "fr", ("Aide et à propos", "Communauté de modding", "Projets", "Qui a fait ceci", "Crédits", "Signaler")),
                                    (4, "es", ("Ayuda e información", "Comunidad de mods", "Proyectos", "Quién hizo esto", "Créditos", "Informar"))):
            game.write(LANGUAGE, struct.pack(">I", number))
            me.click("Help and about" if number == 3 else "Aide et à propos"); me.see(words[5]); shot(code + "-about")
            me.click(words[4]); me.see(words[1]); shot(code + "-credits")
            me.click(words[1]); me.see("Fortune Avenue"); shot(code + "-community")
            me.back_to(words[1])
            me.click(words[2]); me.see("WiiCompiled"); shot(code + "-projects")
            me.back_to(words[1])
            me.back_to(words[5])
            me.click(words[3]); me.see("Nintendo"); shot(code + "-who")
            me.key("Return"); me.see("Claude"); shot(code + "-ai")
            me.key("Return"); time.sleep(2)
            me.back_to(words[0])
        for name in ("F10", "H", "A"): me.key(name)
        time.sleep(2); shot("window")
        check("the game still runs", game.alive())
    except Failure as failure:
        game.shot(run + "/failure.png")
        check("%s: %s" % (failure.kind, failure), False)
    finally: game.stop()


if __name__ == "__main__":
    ask = argparse.ArgumentParser(description=__doc__)
    ask.add_argument("build"); ask.add_argument("--work", default=os.path.expanduser("~/testloop"))
    o = ask.parse_args()
    o.run = os.path.join(o.work, "runs", "about-" + time.strftime("%H%M%S"))
    print(o.run)
    about(o)
    raise SystemExit(1 if updates.failures else 0)
