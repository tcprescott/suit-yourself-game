#!/usr/bin/env python3
"""empty_pipeline_cache.py initial_pipeline_cache.db

Remove the Mario Kart Wii graphics pipelines WiiCompiled compiles at startup."""
import sqlite3
import sys

db = sqlite3.connect(sys.argv[1])
print(db.execute("delete from pipeline_cache").rowcount, "pipelines removed")
db.commit()
db.execute("vacuum")
