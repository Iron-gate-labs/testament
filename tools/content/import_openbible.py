#!/usr/bin/env python3
"""Create the immutable, source-native OpenBible.info reference database."""
import collections
import hashlib
import os
import re
import sqlite3
import stat
import tempfile
import zipfile
from pathlib import Path

from import_web import BOOKS

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "resources/sources/openbible/cross-references.zip"
DIGEST = "650cafbdfe06458e78c67f33ce57cd11162de867f5842240846863e96bcd62f2"
OSIS = """Gen Exod Lev Num Deut Josh Judg Ruth 1Sam 2Sam 1Kgs 2Kgs 1Chr 2Chr Ezra Neh Esth Job Ps Prov
Eccl Song Isa Jer Lam Ezek Dan Hos Joel Amos Obad Jonah Mic Nah Hab Zeph Hag Zech Mal Matt Mark Luke
John Acts Rom 1Cor 2Cor Gal Eph Phil Col 1Thess 2Thess 1Tim 2Tim Titus Phlm Heb Jas 1Pet 2Pet 1John
2John 3John Jude Rev""".split()
CODES = {osis: (i, code) for i, (osis, (code, _)) in enumerate(zip(OSIS, BOOKS), 1)}
LABEL = re.compile(r"([1-3]?[A-Za-z]+)\.([1-9][0-9]{0,2})\.([0-9]{1,3})")


def endpoint(value, chapters, numeric_endpoints):
    match = LABEL.fullmatch(value)
    if not match or match[1] not in CODES:
        raise ValueError("unsupported book or label")
    order, code = CODES[match[1]]
    chapter, verse = int(match[2]), int(match[3])
    if (code, chapter) not in chapters:
        raise ValueError("chapter absent from local structural inventory")
    if (code, chapter, verse) not in numeric_endpoints:
        raise ValueError("endpoint absent from local structural inventory")
    return order * 1000000 + chapter * 1000 + verse


def load(database, quarantine):
    if len(CODES) != 66 or hashlib.sha256(SOURCE.read_bytes()).hexdigest() != DIGEST:
        raise ValueError("unexpected OpenBible.info source archive")
    scripture = (ROOT / "data/scripture/scripture-web-asv.sqlite").as_uri()
    with sqlite3.connect(scripture + "?mode=ro", uri=True) as db:
        inventory = db.execute("SELECT DISTINCT book_code,chapter,verse_label FROM verses").fetchall()
    chapters = {(book, chapter) for book, chapter, _ in inventory}
    numeric = set()
    for book, chapter, label in inventory:
        for part in label.split("-"):
            if part.isdecimal():
                numeric.add((book, chapter, int(part)))
    with zipfile.ZipFile(SOURCE) as archive:
        members = archive.infolist()
        if len(members) != 1:
            raise ValueError("expected one archive member")
        member = members[0]
        if (member.filename != "cross_references.txt" or member.file_size > 12_000_000
                or stat.S_ISLNK(member.external_attr >> 16)):
            raise ValueError("unexpected archive member")
        lines = archive.read(member).decode("utf-8").splitlines()
    expected = "From Verse\tTo Verse\tVotes\t#www.openbible.info CC-BY 2026-11-23"
    if not lines or lines[0] != expected:
        raise ValueError("unexpected dataset header")
    accepted = {}
    rejected = []
    counts = collections.Counter()
    for row, line in enumerate(lines[1:], 2):
        try:
            origin, target, votes = line.split("\t")
            if not re.fullmatch(r"-?[0-9]{1,7}", votes):
                raise ValueError("invalid vote count")
            bounds = target.split("-")
            if len(bounds) not in (1, 2):
                raise ValueError("invalid target range")
            start = endpoint(origin, chapters, numeric)
            first = endpoint(bounds[0], chapters, numeric)
            last = endpoint(bounds[-1], chapters, numeric)
            if first > last:
                raise ValueError("reversed range")
        except ValueError as exc:
            rejected.append(f"{row}\t{exc}\t{line}")
            continue
        key = (start, first, last)
        if key in accepted:
            counts["duplicates"] += 1
        record = (*key, origin, target, int(votes))
        if key not in accepted or record[-1] > accepted[key][-1]:
            accepted[key] = record

    with sqlite3.connect(database) as db:
        db.executescript("""
            PRAGMA application_id=1414746164;
            PRAGMA user_version=1;
            CREATE TABLE provenance(source TEXT NOT NULL, version TEXT NOT NULL,
                url TEXT NOT NULL, license TEXT NOT NULL, sha256 TEXT NOT NULL);
            CREATE TABLE relationships(id INTEGER PRIMARY KEY, source_key INTEGER NOT NULL,
                target_first INTEGER NOT NULL, target_last INTEGER NOT NULL CHECK(target_last>=target_first),
                source_ref TEXT NOT NULL, target_ref TEXT NOT NULL, votes INTEGER NOT NULL,
                UNIQUE(source_key,target_first,target_last));
            CREATE TABLE long_ranges(relationship_id INTEGER PRIMARY KEY REFERENCES relationships(id),
                first_key INTEGER NOT NULL, last_key INTEGER NOT NULL);
        """)
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("INSERT INTO provenance VALUES(?,?,?,?,?)", ("OpenBible.info Cross References",
                   "2026-11-23", "https://www.openbible.info/labs/cross-references/", "CC BY 4.0", DIGEST))
        db.executemany("INSERT INTO relationships(source_key,target_first,target_last,source_ref,target_ref,votes)"
                       " VALUES(?,?,?,?,?,?)", accepted.values())
        db.execute("INSERT INTO long_ranges SELECT id,target_first,target_last FROM relationships "
                   "WHERE target_first/1000<>target_last/1000")
        db.execute("CREATE INDEX target_lookup ON relationships(target_first,target_last)")
        if db.execute("PRAGMA integrity_check").fetchall() != [("ok",)] or db.execute("PRAGMA foreign_key_check").fetchall():
            raise ValueError("database integrity check failed")
    quarantine.write_text("line\treason\toriginal record\n" + "\n".join(rejected) + "\n", encoding="utf-8")
    print(f"Input {len(lines)-1}; imported {len(accepted)}; quarantined {len(rejected)}; duplicates {counts['duplicates']}")


if __name__ == "__main__":
    destination = ROOT / "data/datasets/openbible-connections.sqlite"
    rejected = destination.parent / "cross-references-quarantine.tsv"
    if destination.exists() or rejected.exists():
        raise SystemExit("Move the previous database and quarantine report before rebuilding.")
    with tempfile.TemporaryDirectory(dir=destination.parent) as staging:
        staged_db, staged_rejected = Path(staging) / "database", Path(staging) / "rejected"
        load(staged_db, staged_rejected)
        os.link(staged_db, destination)
        os.link(staged_rejected, rejected)
