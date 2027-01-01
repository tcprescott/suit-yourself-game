"""suit_yourself [--setup] [--disc FILE | --rebuild] [--no-start] [-- arguments for the game]

Without anything: starts the game, or opens the setup window when there is no finished game yet.
  --setup       open the setup window even if the game is ready
  --disc FILE   make the game from this disc file without a window, and then start it
  --rebuild     the same, from the disc that was used before
  --no-start    don't start it afterwards
  --link LINK   alone: a link that the player opened, see links.py
"""
import argparse
import sys
from pathlib import Path


def main():
    from . import game, links
    from .places import Places
    arguments = sys.argv[1:]
    # Whoever makes a link decides what is in it, and on Windows quotes in it could look like more arguments. So nothing
    # after the link counts.
    if arguments[:1] == ["--link"]:
        link = arguments[1] if len(arguments) > 1 else None    # Linux's menu starts the program without one
        if link and links.deliver(Places(), link):
            return
        arguments = []
    extra = []
    if "--" in arguments:
        extra = arguments[arguments.index("--") + 1:]
        arguments = arguments[:arguments.index("--")]
    parser = argparse.ArgumentParser(prog="suit_yourself", description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--setup", action="store_true")
    parser.add_argument("--disc", type=Path)
    parser.add_argument("--rebuild", action="store_true")
    parser.add_argument("--no-start", action="store_true")
    parser.add_argument("--watch", type=int, help=argparse.SUPPRESS)    # see game.py
    options = parser.parse_args(arguments)
    places = Places()

    if options.watch:
        game.watch(places, options.watch, extra)
        return

    if options.disc or options.rebuild:
        from .run import Problem
        from .work import make
        shown = None

        def tell(now):
            nonlocal shown
            line = f"{int(now.part * 100):3}%  Step {now.step} of {now.steps}: {now.title}"
            if line != shown:
                shown = line
                print(line, flush=True)
        try:
            make(places, options.disc and options.disc.absolute(), tell)
            print("Done", flush=True)
        except Problem as problem:
            sys.exit(f"{problem}\nDetails: {places.log}")
    elif options.setup or not places.is_ready():
        from .window import Window
        with links.SetupOpen(places):
            finished = Window(places).run()
        if not finished:
            links.forget(places)
            return
    if not options.no_start:
        game.start(places, extra)


if __name__ == "__main__":
    main()
