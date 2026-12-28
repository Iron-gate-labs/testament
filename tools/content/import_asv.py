#!/usr/bin/env python3
"""Add the American Standard Version to the World English Bible database."""
import hashlib
import re
import sqlite3
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

from import_web import BOOKS, require

ALIASES = {
    "SOL": "SNG", "EZE": "EZK", "JOE": "JOL", "NAH": "NAM", "MAR": "MRK",
    "JOH": "JHN", "PHI": "PHP", "JAM": "JAS", "1JO": "1JN", "2JO": "2JN", "3JO": "3JN",
}
BASE = Path(__file__).resolve().parents[2]
SOURCE = BASE / "resources/sources/asv"
ARCHIVE = "eng-asv_vpl.zip"
ARCHIVE_DIGEST = "6c41b8020cba9cf7041689f2356c55859e28023405537388be08bad93df2b050"
TRANSLATION = "eng-asv"
SOURCE_URL = "https://ebible.org/details.php?id=eng-asv"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def read_source():
    require(digest((SOURCE / ARCHIVE).read_bytes()) == ARCHIVE_DIGEST,
            "ASV archive differs from the pinned edition")
    files = {}
    with zipfile.ZipFile(SOURCE / ARCHIVE) as archive:
        for suffix in ("_vpl.xml", "_vpl.txt", "_about.htm"):
            name = TRANSLATION + suffix
            require(archive.getinfo(name).file_size < 12_000_000, f"Oversized {name}")
            files[name] = archive.read(name)
    xml = ET.fromstring(files[TRANSLATION + "_vpl.xml"])
    plain = files[TRANSLATION + "_vpl.txt"].decode("utf-8-sig").splitlines()
    require(xml.tag == "verseFile" and len(xml) == len(plain) == 31102, "Unexpected ASV source structure")
    pattern = re.compile(r"(\S+) ([1-9][0-9]*):([1-9][0-9]*) (.*)")
    rows = []
    seen = set()
    chapter_count = set()
    for index, (element, line) in enumerate(zip(xml, plain), 1):
        match = pattern.fullmatch(line)
        require(match is not None and element.tag == "v" and not len(element)
                and not (element.tail or "").strip(),
                f"Bad ASV record {index}")
        plain_book, chapter, verse, text = match.groups()
        book = ALIASES.get(plain_book, plain_book)
        require(element.attrib == {"b": book, "c": chapter, "v": verse}, f"ASV label mismatch at {index}")
        # The text edition preserves supplied-word brackets. XML omits them.
        # This comparison does not alter the text saved from the plain representation.
        require((element.text or "").rstrip() == text.replace("[", "").replace("]", "").rstrip(),
                f"ASV text disagreement at {index}")
        key = (book, int(chapter), verse)
        require(key not in seen, f"Duplicate ASV reference {key}")
        seen.add(key)
        chapter_count.add(key[:2])
        rows.append((*key, index, text))
    require(list(dict.fromkeys(row[0] for row in rows)) == [code for code, _ in BOOKS]
            and len(chapter_count) == 1189, "ASV book/chapter coverage mismatch")
    return files, rows


def main():
    directory = BASE / "data/scripture"
    output = directory / "scripture-web-asv.sqlite"
    require(not output.exists(), f"Refusing to overwrite {output}")
    files, rows = read_source()
    with tempfile.TemporaryDirectory(prefix=".asv-", dir=directory) as staging:
        stage = Path(staging) / "scripture.sqlite"
        web = (directory / "scripture.sqlite").as_uri() + "?mode=ro"
        with sqlite3.connect(web, uri=True) as original, sqlite3.connect(stage) as db:
            original.backup(db)
            db.execute("PRAGMA foreign_keys=ON")
            with db:
                db.execute("INSERT INTO translations VALUES(?,?,?,?,?,?)",
                           (TRANSLATION, "American Standard Version", "1901 (eBible.org VPL snapshot)",
                            "Public domain", SOURCE_URL, files[TRANSLATION + "_about.htm"].decode("utf-8")))
                db.executemany("INSERT INTO verses(translation_id,book_code,chapter,verse_label,source_order,text)"
                               " VALUES(?,?,?,?,?,?)", ((TRANSLATION, *row) for row in rows))
                db.executemany("INSERT INTO import_manifest VALUES(?,?,?)",
                               ((TRANSLATION, name, digest(data)) for name, data in files.items()))
                db.execute("INSERT INTO import_manifest VALUES(?,?,?)", (TRANSLATION, ARCHIVE, ARCHIVE_DIGEST))
                db.execute("INSERT INTO verse_fts(verse_fts) VALUES('rebuild')")
                db.execute("INSERT INTO verse_fts(verse_fts,rank) VALUES('integrity-check',1)")
                require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], "Integrity check failed")
                require(not db.execute("PRAGMA foreign_key_check").fetchall(), "Foreign key check failed")
                web_query = "SELECT * FROM verses WHERE translation_id='engwebp' ORDER BY id"
                require(db.execute(web_query).fetchall() == original.execute(web_query).fetchall(),
                        "Qualified WEB rows differ")
                stored = db.execute("SELECT book_code,chapter,verse_label,source_order,text FROM verses"
                                    " WHERE translation_id=? ORDER BY source_order", (TRANSLATION,)).fetchall()
                require(stored == rows, "Stored ASV rows differ from publisher plain text")
                hits = db.execute("SELECT count(*) FROM verse_fts JOIN verses ON verses.id=verse_fts.rowid"
                                  " WHERE verse_fts MATCH 'faith' AND translation_id=?", (TRANSLATION,)).fetchone()[0]
                require(hits > 0, "ASV FTS qualification failed")
            print(f"PASS: {len(rows)} ASV records, 1,189 ASV chapters, {hits} ASV faith hits")
            print("PASS: Exact stored ASV text, original WEB rows, SQLite integrity, foreign keys and FTS5")
        output.hardlink_to(stage)
    print(output)


if __name__ == "__main__":
    main()
