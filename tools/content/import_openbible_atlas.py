#!/usr/bin/env python3
"""Stage the 2007 OpenBible.info point gazetteer and native ESV labels."""
import csv
import hashlib
import os
import re
import sqlite3
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/openbible/geography-2007.tsv"
DIGEST = "6bf810b94aabddf09f5c76b0a94a738359b5805c31a2b955ef149fd3823ce556"
LABELS = """Gen Ex Lev Num Deut Josh Judg Ruth 1_Sam 2_Sam 1_Kgs 2_Kgs 1_Chr 2_Chr Ezra Neh Est Job Ps Prov
Eccl Sng Isa Jer Lam Ezek Dan Hos Joel Amos Obad Jonah Mic Nahum Hab Zeph Hag Zech Mal Matt Mark Luke
John Acts Rom 1_Cor 2_Cor Gal Eph Phil Col 1_Thes 2_Thes 1_Tim 2_Tim Titus Phlm Heb Jas 1_Pet 2_Pet 1_John
2_John 3_John Jude Rev""".split()
from import_web import BOOKS

BOOK_CODES = {label.replace("_", " "): code for label, (code, _) in zip(LABELS, BOOKS)}
COORDINATE = re.compile(r"~?([+-]?[0-9]+(?:\.[0-9]+)?)\??")
REFERENCE = re.compile(r"(.+?) ([1-9][0-9]{0,2}):([0-9]+(?:[-–][0-9]+)?)")


def load(path):
    source = SOURCE.read_bytes()
    if hashlib.sha256(source).hexdigest() != DIGEST or len(BOOK_CODES) != 66:
        raise ValueError("unexpected geography snapshot")
    rows = csv.reader(source.decode("utf-8-sig").splitlines(), delimiter="\t", quoting=csv.QUOTE_NONE)
    if next(rows) != ["ESV Name", "KMZ Name", "Lat", "Lon", "Passages", "Comment"]:
        raise ValueError("unexpected header")
    data = ROOT / "data/scripture/scripture.sqlite"
    with sqlite3.connect(data.as_uri() + "?mode=ro", uri=True) as scripture:
        chapters = set(scripture.execute("SELECT DISTINCT book_code,chapter FROM verses"))
    counts = dict(places=0, markers=0, references=0, unresolved_references=0)
    with sqlite3.connect(path) as db:
        db.executescript("""
            PRAGMA application_id=1414746165;
            PRAGMA user_version=1;
            PRAGMA foreign_keys=ON;
            CREATE TABLE provenance(source TEXT NOT NULL, version TEXT NOT NULL, url TEXT NOT NULL,
                                    license TEXT NOT NULL, sha256 TEXT NOT NULL);
            CREATE TABLE places(id TEXT PRIMARY KEY, name TEXT NOT NULL, alternate TEXT NOT NULL,
              lat REAL CHECK(lat BETWEEN -90 AND 90), lon REAL CHECK(lon BETWEEN -180 AND 180),
              certainty TEXT NOT NULL, coordinate_text TEXT NOT NULL, note TEXT NOT NULL,
              CHECK((lat IS NULL)=(lon IS NULL)));
            CREATE TABLE refs(place_id TEXT REFERENCES places(id), original TEXT NOT NULL,
              book TEXT NOT NULL, chapter INTEGER NOT NULL, PRIMARY KEY(place_id,original));
            CREATE INDEX atlas_chapter ON refs(book,chapter);
        """)
        db.execute("INSERT INTO provenance VALUES(?,?,?,?,?)", ("OpenBible.info Bible Geocoding",
            "2007 raw geography snapshot", "https://www.openbible.info/geo/data/places.txt", "CC BY 4.0", DIGEST))
        for row in rows:
            if len(row) == 5:
                row.append("")
            name, alternate, latitude, longitude, refs, note = row
            if not name:
                raise ValueError("missing place name")
            # Publisher's distinct numbered names remain distinct. Stable IDs depend on exact source names.
            key = hashlib.sha256(name.encode()).hexdigest()[:20]
            la, lo = COORDINATE.fullmatch(latitude), COORDINATE.fullmatch(longitude)
            lat, lon = None, None
            certainty = "Unknown or non-point location"
            if la and lo:
                lat, lon = float(la[1]), float(lo[1])
                if not (-90 <= lat <= 90 and -180 <= lon <= 180):
                    raise ValueError(f"out of range coordinates for {name}")
                certainty = "Uncertain publisher identification" if ("?" in latitude+longitude or "~" in latitude+longitude) else "Publisher point estimate"
                counts["markers"] += 1
            db.execute("INSERT INTO places VALUES(?,?,?,?,?,?,?,?)",
                       (key, name, alternate, lat, lon, certainty, f"{latitude} / {longitude}", note))
            counts["places"] += 1
            for reference in dict.fromkeys(refs.split(", ")):
                if not reference:
                    continue
                matched = REFERENCE.fullmatch(reference)
                code, chapter = (BOOK_CODES.get(matched[1], ""), int(matched[2])) if matched else ("", 0)
                if (code, chapter) not in chapters:
                    code, chapter = "", 0
                    counts["unresolved_references"] += 1
                db.execute("INSERT INTO refs VALUES(?,?,?,?)", (key, reference, code, chapter))
                counts["references"] += 1
        if db.execute("PRAGMA integrity_check").fetchone() != ("ok",) or db.execute("PRAGMA foreign_key_check").fetchall():
            raise ValueError("failed database qualification")
    print(counts)


if __name__ == "__main__":
    destination = ROOT / "data/datasets/openbible-atlas.sqlite"
    if destination.exists():
        raise SystemExit("Move the previous dataset before rebuilding.")
    with tempfile.TemporaryDirectory(dir=destination.parent) as staging:
        database = Path(staging) / "atlas"
        load(database)
        os.link(database, destination)
