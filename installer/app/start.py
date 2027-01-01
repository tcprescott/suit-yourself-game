"""Runs the setup program from the folder it is in, whatever Python settings this computer has."""
import runpy
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
runpy.run_module("suit_yourself", run_name="__main__", alter_sys=True)
