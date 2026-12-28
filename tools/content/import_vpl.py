#!/usr/bin/env python3
"""Add the World English Bible British Edition and the Geneva Bible 1599 (eBible.org verse-per-line text)."""
import hashlib
import io
import os
import re
import sqlite3
import tempfile
import zipfile
from pathlib import Path

from import_asv import ALIASES
from import_web import require

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "resources/sources"
LINE = re.compile(r"([A-Z0-9]{3}) ([1-9][0-9]{0,2}):([0-9]{1,3}[a-z]?(?:-[0-9]{1,3}[a-z]?)?) (.*)")
EDITIONS = [
    {"id": "engwebpb", "name": "World English Bible British Edition",
     "edition": "2020 stable text, publisher archive 2026-11-24",
     "license": "Public domain; World English Bible is a trademark of eBible.org",
     "url": "https://ebible.org/bible/details.php?id=engwebpb",
     "about": "eBible.org. British/International English, Protestant 66-book edition. Publisher verse text preserved.",
     "archive": "web/engwebpb_vpl.zip", "records": 31103,
     "digest": "03085e641d0b8a19d930a6f3951f10907af6a366b2ead4044e70956fb79e1de1"},
    {"id": "enggnv", "name": "Geneva Bible 1599",
     "edition": "eBible digital edition, publisher record dated 2024-03-16",
     "license": "Public domain",
     "url": "https://ebible.org/bible/details.php?id=enggnv",
     "about": "Courtesy of eBible.org and contributors. Original spelling retained.",
     "archive": "geneva/enggnv_vpl.zip", "records": 31090,
     "digest": "faa35b12d04bdacda78b5b53b35bc241d576c63e5d6cd5bccd99bb337b8f7ade"},
]


def read_edition(edition):
    raw = (SOURCES / edition["archive"]).read_bytes()
    require(hashlib.sha256(raw).hexdigest() == edition["digest"], f"{edition['archive']} differs from the pinned edition")
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        member = archive.getinfo(edition["id"] + "_vpl.txt")
        require(member.file_size <= 16 * 1024 * 1024, "oversized verse file")
        lines = archive.read(member).decode("utf-8-sig").splitlines()
    rows, seen = [], set()
    for order, line in enumerate(lines, 1):
        match = LINE.fullmatch(line)
        require(match is not None, f"{edition['id']}: unexpected line {order}")
        book, chapter, label, text = match.groups()
        key = (ALIASES.get(book, book), int(chapter), label)
        require(key not in seen, f"{edition['id']}: duplicate {key}")
        seen.add(key)
        rows.append((edition["id"], *key, order, text))
    require(len(rows) == edition["records"] and len({r[1] for r in rows}) == 66 and
            len({r[1:3] for r in rows}) == 1189, f"{edition['id']}: unexpected coverage")
    return rows


def build(base, output):
    require(not output.exists(), f"Refusing to overwrite {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        stage = Path(folder) / "scripture.sqlite"
        with sqlite3.connect(base.as_uri() + "?mode=ro", uri=True) as original, sqlite3.connect(stage) as db:
            original.backup(db)
            db.execute("PRAGMA foreign_keys=ON")
            for edition in EDITIONS:
                rows = read_edition(edition)
                db.execute("INSERT INTO translations VALUES(?,?,?,?,?,?)",
                           tuple(edition[k] for k in ("id", "name", "edition", "license", "url", "about")))
                db.executemany("INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text)"
                               " VALUES(?,?,?,?,?,?)", rows)
                db.execute("INSERT INTO import_manifest VALUES(?,?,?)",
                           (edition["id"], Path(edition["archive"]).name, edition["digest"]))
                print(f"PASS {edition['id']}: {len(rows)} records")
            db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
            db.execute("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)")
            require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)] and
                    not db.execute("PRAGMA foreign_key_check").fetchall(), "integrity check failed")
        os.link(stage, output)


if __name__ == "__main__":
    build(ROOT / "data/scripture/scripture-sprint05-segond.sqlite", ROOT / "data/release/scripture.sqlite")
