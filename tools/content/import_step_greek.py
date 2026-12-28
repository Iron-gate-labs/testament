#!/usr/bin/env python3
"""Add the STEP Bible Greek lexicon (TBESG, CC BY 4.0) to the Strong's lexicon.

Changes made to the publisher file: identifiers normalized, markup removed, search text rebuilt.
Where STEP defines a Strong's number, its entry replaces the older Strong's Greek entry.
"""
import hashlib
import os
import re
import sqlite3
import tempfile
import unicodedata
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/step/TBESG.tsv"
DIGEST = "734a5b64a1152f67604bf09d32f15c0ba537151961752fcf168087b41b4d93ea"
REVISION = "5de0a47f35f0fc13dfe1430d104e5db8a4285f9c"


class Plain(HTMLParser):
    def __init__(self):
        super().__init__()
        self.parts = []

    def handle_data(self, text):
        self.parts.append(text)

    def handle_starttag(self, tag, attrs):
        if tag in {"br", "li", "p"}:
            self.parts.append("\n")


def plain(text):
    parser = Plain()
    parser.feed(text)
    parser.close()
    return "".join(parser.parts).strip()


def entries():
    data = SOURCE.read_bytes()
    if hashlib.sha256(data).hexdigest() != DIGEST:
        raise ValueError("STEP Greek file differs from the pinned revision")
    rows = {}
    for line in data.decode("utf-8-sig").splitlines():
        fields = line.split("\t")
        if not re.fullmatch(r"G\d+", fields[0]):
            continue
        if len(fields) < 8:
            raise ValueError("unexpected Greek lexicon row")
        match = re.match(r"G0*(\d+)([A-Z]?)\s", fields[1] + " ")
        if not match:
            raise ValueError("missing extended Strong's identifier")
        key = "G" + match[1] + match[2]
        if key in rows:
            raise ValueError("duplicate extended Strong's identifier")
        lemma, transliteration, morphology, gloss, definition = fields[3:8]
        definition = plain(definition)
        search = " ".join((key, lemma, transliteration, gloss, definition)).casefold()
        folded = "".join(c for c in unicodedata.normalize("NFD", search) if not unicodedata.category(c).startswith("M"))
        rows[key] = (key, "step-tbesg", "Greek", lemma, transliteration, morphology, definition, "", gloss, folded)
    if len(rows) <= 10000:
        raise ValueError("unexpected STEP Greek coverage")
    return rows


def build(base, output):
    if output.exists():
        raise SystemExit("Move the existing database before rebuilding.")
    output.parent.mkdir(parents=True, exist_ok=True)
    rows = entries()
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        stage = Path(folder) / "lexicon.sqlite"
        with sqlite3.connect(base.as_uri() + "?mode=ro", uri=True) as original, sqlite3.connect(stage) as db:
            original.backup(db)
            db.execute("PRAGMA foreign_keys=ON")
            db.execute("INSERT INTO editions VALUES(?,?,?,?,?,?)",
                       ("step-tbesg", "STEP Bible, based on work at Tyndale House Cambridge", REVISION, "CC BY 4.0",
                        f"https://github.com/STEPBible/STEPBible-Data/tree/{REVISION}/Lexicons", DIGEST))
            db.executemany("DELETE FROM entries WHERE id=?", ((key,) for key in rows))
            db.executemany("INSERT INTO entries VALUES(?,?,?,?,?,?,?,?,?,?)", rows.values())
            if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or db.execute("PRAGMA foreign_key_check").fetchall():
                raise ValueError("lexicon integrity failure")
        os.link(stage, output)
    print(f"{len(rows)} STEP Greek entries")


if __name__ == "__main__":
    build(ROOT / "data/datasets/strongs-lexicon.sqlite", ROOT / "data/release/lexicon.sqlite")
