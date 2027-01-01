"""The whole job, from the disc file to the finished game. The window and the command line both run this."""
import shutil

from . import build, disc
from .run import Problem, Runner

SPACE = 3 << 30


def make(places, path, progress, runner=None):
    """path is the disc file, or None to make the game again from the disc that is there already."""
    with runner or Runner(places.log) as run:
        run.log(f"Suit Yourself {places.recipe['version']} for {places.recipe['target']}")
        try:
            if path is not None:
                progress(0, "Checking your disc file")
                disc.check(places, run, path)
                places.data.mkdir(parents=True, exist_ok=True)
                if shutil.disk_usage(places.data).free < SPACE:
                    raise Problem(build.FULL)
                progress(0.01, "Copying the game from your disc file")
                disc.extract(places, run, path, lambda part: progress(0.01 + 0.09 * part, "Copying the game from your disc file"))
            build.Build(places, run, lambda part, text: progress(0.1 + 0.9 * part, text)).everything()
        except Problem as problem:
            run.log(f"Stopped: {problem}")
            raise
        except OSError as error:
            run.log(f"Stopped: {error!r}")
            if error.errno == 28 or getattr(error, "winerror", None) == 112:
                raise Problem(build.FULL) from error
            raise Problem(build.BROKEN) from error
        except Exception as error:
            import traceback
            run.log(traceback.format_exc())
            if type(error).__name__ == "Cancelled":
                raise
            raise Problem(build.BROKEN) from error
