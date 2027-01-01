"""The whole job, from the disc file to the finished game. The window and the command line both run this."""
import shutil

from . import build, disc
from .progress import STEPS, Progress
from .run import Problem, Runner

SPACE = 3 << 30


def make(places, path, tell, runner=None):
    """path is the disc file, or None to make the game again from the disc that is there already.
    `tell` is handed a progress.Now whenever there is news."""
    progress = Progress(tell, [name for name in STEPS if path is not None or name != "disc"])
    with runner or Runner(places.log) as run:
        run.log(f"Suit Yourself {places.recipe['version']} for {places.recipe['target']}")
        try:
            if path is not None:
                progress.begin("disc")
                disc.check(places, run, path)
                places.data.mkdir(parents=True, exist_ok=True)
                if shutil.disk_usage(places.data).free < SPACE:
                    raise Problem(build.FULL)
                disc.extract(places, run, path, progress.steady)
            build.Build(places, run, progress).everything()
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
