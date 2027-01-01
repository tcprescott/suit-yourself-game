#!/usr/bin/env python3
"""shader_list.py OUT.db LIST.db [LIST.db ...]

Merge the shader lists of several runs into OUT.db. Save it as initial_pipeline_cache.db beside the
program, and the game prepares all of those shaders before it starts.

Each run adds the shaders it met to Cache/pipeline_cache.db in WiiCompiled's data folder; that is a LIST.db.
Close the game before reading it, and leave any pipeline_cache.db-wal beside it: that holds the newest
ones. The lists describe the game's own effects, so they are made from your disc like everything else:
never commit or share them."""
import os
import sqlite3
import sys

COLUMNS = "type, hash, config_version, config_size, config, first_frame_used"


def main(out, lists):
    rows, schema, version = {}, None, None
    for path in lists:
        if not os.path.isfile(path):
            sys.exit("no such list: " + path)
        db = sqlite3.connect(path)
        tables = [s for (s,) in db.execute("select sql from sqlite_master where sql is not null")]
        this = db.execute("select value from aurora_schema").fetchone()[0]
        if version not in (None, this):
            sys.exit("%s was made by a different version of the program" % path)
        schema, version = schema or tables, this
        before = len(rows)
        for row in db.execute("select %s from pipeline_cache" % COLUMNS):
            key = row[:3]
            if key not in rows or row[5] < rows[key][5]:
                rows[key] = row
        db.close()
        print("%s: %d new" % (os.path.basename(path), len(rows) - before))
    part = out + ".part"
    if os.path.exists(part):
        os.remove(part)
    db = sqlite3.connect(part)
    for sql in schema:
        db.execute(sql)
    db.execute("insert into aurora_schema (value) values (?)", (version,))
    db.executemany("insert into pipeline_cache (%s) values (?,?,?,?,?,?)" % COLUMNS, rows.values())
    db.commit()
    db.close()
    os.replace(part, out)
    print("%s: %d shaders" % (out, len(rows)))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2:])
