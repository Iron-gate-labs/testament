#!/usr/bin/env python3
"""Qualify eBible.org's YLT VPL edition into a new combined snapshot."""
import hashlib
import os
import re
import sqlite3
import stat
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

from import_asv import ALIASES
from import_web import BOOKS, require

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/ylt/engylt_vpl.zip"
DIGEST = "653e9f1d8487de46e11574165a6355d3135ae378fb2198ee4128dedc06c8ca56"
URL = "https://ebible.org/Bible/details.php?id=engylt"


def read_publisher(source=SOURCE, digest=DIGEST, edition="engylt", expected=31102):
    require(hashlib.sha256(source.read_bytes()).hexdigest() == digest, "YLT archive checksum mismatch")
    files = {}
    with zipfile.ZipFile(source) as archive:
        for name in (edition + "_vpl.txt", edition + "_vpl.xml", edition + "_about.htm"):
            entry = archive.getinfo(name)
            require(entry.file_size < 8000000 and not stat.S_ISLNK(entry.external_attr >> 16), "invalid publisher file")
            files[name] = archive.read(entry)
    xml = ET.fromstring(files[edition + "_vpl.xml"])
    lines = files[edition + "_vpl.txt"].decode("utf-8-sig").splitlines()
    require(xml.tag == "verseFile" and len(xml) == len(lines) == expected, "unexpected representation size")
    records, seen = [], set()
    pattern = re.compile(r"(\S+) ([1-9][0-9]*):([0-9]+(?:[a-z]|-[0-9]+[a-z]?)?) (.*)")
    for order, (entry, line) in enumerate(zip(xml, lines), 1):
        matched = pattern.fullmatch(line)
        require(entry.tag == "v" and not len(entry) and matched is not None, f"invalid row {order}")
        book, chapter, verse, text = matched.groups()
        book = ALIASES.get(book, book)
        require(entry.attrib == {"b": book, "c": chapter, "v": verse}, f"reference mismatch at {order}")
        # VPL is stored byte-for-character. Normalize presentation for comparison with XML only.
        require((entry.text or "").rstrip() == text.replace("[", "").replace("]", "").rstrip(),
                f"text mismatch at {order}")
        key = (book, int(chapter), verse)
        require(key not in seen, f"duplicate YLT verse {key}")
        seen.add(key)
        records.append((*key, order, text))
    require(list(dict.fromkeys(row[0] for row in records)) == [code for code, _ in BOOKS] and
            len({row[:2] for row in records}) == 1189, "unexpected canonical coverage")
    return files, records


def build_snapshot(base, output, source, digest, edition, title, url, expected, search_term="faith"):
    require(not output.exists(), "move existing output before rebuilding")
    files, records = read_publisher(source, digest, edition, expected)
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        stage = Path(folder) / "scripture.sqlite"
        with sqlite3.connect(base.as_uri()+"?mode=ro", uri=True) as original, sqlite3.connect(stage) as db:
            original.backup(db)
            db.execute("PRAGMA foreign_keys=ON")
            db.execute("INSERT INTO translations VALUES(?,?,?,?,?,?)",
                       (edition, title, "eBible.org VPL snapshot",
                        "Public domain", url, files[edition + "_about.htm"].decode("utf-8")))
            db.executemany("INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text)"
                           " VALUES(?,?,?,?,?,?)", ((edition,*r) for r in records))
            for name, data in files.items():
                db.execute("INSERT INTO import_manifest VALUES(?,?,?)", (edition, name, hashlib.sha256(data).hexdigest()))
            db.execute("INSERT INTO import_manifest VALUES(?,?,?)", (edition, source.name, digest))
            db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
            db.execute("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)")
            query = "SELECT * FROM verses WHERE translation_id<>? ORDER BY id"
            require(db.execute(query,(edition,)).fetchall() == original.execute(query,(edition,)).fetchall(), "baseline records changed")
            require(db.execute("SELECT book_code,chapter,verse_label,source_order,text FROM verses "
                               "WHERE translation_id=? ORDER BY source_order",(edition,)).fetchall()==records,
                    "stored YLT text differs from publisher")
            require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)] and
                    not db.execute("PRAGMA foreign_key_check").fetchall(), "integrity check failed")
            hits = db.execute("SELECT count(*) FROM verse_fts JOIN verses ON verses.id=verse_fts.rowid "
                              "WHERE verse_fts MATCH ? AND translation_id=?",(search_term,edition)).fetchone()[0]
            require(hits > 0, "YLT index search qualification failed")
        os.link(stage, output)
    print(f"PASS {len(records)} {edition} records, 1,189 chapters, {hits} {search_term} matches; exact stored text; unchanged prior editions")


if __name__ == "__main__":
    base = ROOT / "data/scripture/scripture-web-asv.sqlite"
    build_snapshot(base, base.with_name("scripture-web-asv-ylt.sqlite"), SOURCE, DIGEST,
                   "engylt", "Young’s Literal Translation", URL, 31102)
