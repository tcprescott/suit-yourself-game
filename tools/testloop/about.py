#!/usr/bin/env python3
"""about.py BUILD [--work DIR]: goes through Suit Yourself > Help and about. BUILD is a folder that build.sh printed.

It opens every tab, checks that only a click on a line sends its page to the browser, and that Back leads where it should. Pictures are in the run's folder, which it prints; look at them for the look itself."""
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
        me.click("Who made this?"); me.see("unofficial fan project"); me.see("Synack"); shot("who")
        me.click("License"); me.see("GNU GPL"); me.see("remains under its owners"); shot("license")
        me.click("Community"); me.see("Custom Street World Tour"); shot("community")
        check("no page was opened by looking around", not os.path.exists(opened))
        me.click("Fortune Avenue"); time.sleep(3)
        with open(opened) as f: pages = f.read().split()
        check("a click opened its page: %s" % pages, pages == ["https://github.com/FortuneStreetModding/fortune-avenue-qt"])
        me.see("Its page is open"); shot("opened")
        me.click("Downloads"); me.see("nikkums.io"); shot("downloads")
        me.click("Projects"); me.see("WiiCompiled"); shot("projects")
        for _ in range(17): me.key("Down")
        me.see("AppImage runtime"); shot("projects-end")
        me.back_to("Tournament")
        # The longest texts, in the languages that have their own. Only our words change: the disc was read in English.
        for number, code, words in ((3, "fr", ("Aide et à propos", "À propos", "Qui a fait ceci", "Licence", "Communauté", "À télécharger", "Projets")),
                                    (4, "es", ("Ayuda e información", "Información", "Quién hizo esto", "Licencia", "Comunidad", "Descargas", "Proyectos"))):
            game.write(LANGUAGE, struct.pack(">I", number))
            me.click("Help and about" if number == 3 else "Aide et à propos"); me.see(words[6])
            for tab in words[6:3:-1]:
                me.click(tab, whole=True); shot("%s-%s" % (code, tab.replace(" ", "-")))
            me.click(words[1], whole=True); me.click(words[2]); me.see("Nintendo"); shot(code + "-who")
            me.click(words[3]); me.see("GNU GPL"); shot(code + "-license")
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
