#!/usr/bin/env python3
"""Stage the already-qualified OSHB XML as an optional Scripture reader edition."""
import csv
import hashlib
import os
from pathlib import Path
import sqlite3
import tempfile
import xml.etree.ElementTree as ET

from import_web import BOOKS, require
from import_ylt import ROOT

SOURCE = ROOT / "resources/sources/oshb"
EDITION = "oshb"
MANIFEST = "1195504bbf7f33666ffaca847ccaa2945e0a62c0c7e1bb3faef28e86343a52c3"


def source_rows():
    coverage = SOURCE/"coverage.tsv"
    require(hashlib.sha256(coverage.read_bytes()).hexdigest() == MANIFEST, "OSHB manifest changed")
    with coverage.open() as stream:
        inventory = list(csv.DictReader(stream, delimiter="\t"))
    verses, files = [], []
    count = 0
    for entry, (code, _) in zip(inventory, BOOKS[:39], strict=True):
        osis = entry["osis"]
        filename = f"{osis}.xml"
        data = (SOURCE/filename).read_bytes()
        require(hashlib.sha256(data).hexdigest() == entry["sha256"], f"changed source: {filename}")
        seen, chapters = set(), set()
        words = 0
        for verse in ET.fromstring(data).iterfind(".//{*}verse"):
            book, chapter, label = verse.attrib["osisID"].split(".")
            require(book == osis and (chapter,label) not in seen, "invalid OSHB reference")
            seen.add((chapter,label))
            chapters.add(chapter)
            text = []
            for node in verse:
                tag = node.tag.rsplit("}",1)[-1]
                require(tag in ("w", "seg", "note"), f"unexpected OSHB element: {tag}")
                if tag != "note":
                    text.append("".join(node.itertext()))
                words += tag == "w"
            verses.append((code, int(chapter), label, len(verses)+1, " ".join(filter(None,text))))
        require((len(seen), len(chapters), words) == tuple(int(entry[k]) for k in ("verses", "chapters", "words")),
                f"coverage mismatch: {filename}")
        files.append((EDITION, filename, entry["sha256"]))
        count += words
    require(len(verses)==23213 and count==305507, "unexpected OSHB total")
    return verses, files


def build(base, output):
    require(not output.exists(), "refusing to overwrite snapshot")
    verses, files = source_rows()
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        stage = Path(tmp)/"scripture.sqlite"
        with sqlite3.connect(base.as_uri()+"?mode=ro", uri=True) as original, sqlite3.connect(stage) as db:
            original.backup(db)
            db.execute("PRAGMA foreign_keys=ON")
            db.execute("INSERT INTO translations VALUES(?,?,?,?,?,?)",
                       (EDITION, "Open Scriptures Hebrew Bible", "WLC · OSHB db6c5c9",
                        "WLC public domain · OSHB annotations CC BY 4.0",
                        "https://github.com/openscriptures/morphhb/tree/db6c5c9b46b8f39346f10915ddb1a70dcd429901",
                        "WLC main text with publisher segmentation. Original annotations by the Open Scriptures Hebrew Bible Project."))
            db.executemany("INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text) "
                           "VALUES(?,?,?,?,?,?)", ((EDITION,*row) for row in verses))
            db.executemany("INSERT INTO import_manifest VALUES(?,?,?)",
                           files+[(EDITION,"coverage.tsv",MANIFEST)])
            db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
            db.execute("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)")
            require(db.execute("SELECT book_code,chapter,verse_label,source_order,text FROM verses "
                               "WHERE translation_id=? ORDER BY source_order",(EDITION,)).fetchall() == verses,
                    "stored OSHB differs from extracted publisher text")
            for table, where in (("verses","WHERE translation_id<>'oshb'"), ("original_tokens","")):
                require(db.execute(f"SELECT * FROM {table} {where} ORDER BY 1,2").fetchall() ==
                        original.execute(f"SELECT * FROM {table} ORDER BY 1,2").fetchall(), f"earlier {table} changed")
            require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)] and
                    not db.execute("PRAGMA foreign_key_check").fetchall(), "OSHB database integrity failure")
        os.link(stage,output)


if __name__ == "__main__":
    folder = ROOT/"data/scripture"
    build(folder/"scripture-sprint05.sqlite", folder/"scripture-sprint05-oshb.sqlite")
    print("PASS OSHB: 39 books, 929 chapters, 23,213 verses and 305,507 main-text words")
